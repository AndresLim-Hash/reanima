// Opens the plugin editor offscreen with a synthetic sample loaded, saves a PNG of each
// tab and checks what only exists with a real processor and editor: the mouse on the
// waveform, the tooltips, saving and loading state, background loads.
// Usage: ReanimaSnapshot.exe <output folder>

#include <map>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "EditPage.h"
#include "FxPage.h"
#include "MasterStage.h"
#include "FxRack.h"
#include "FactoryPresets.h"
#include "SampleBrowser.h"
#include "SampleTags.h"
#include "HelpText.h"
#include "StepFx.h"
#include "PatternPresets.h"
#include "ChdKeysPanel.h"
#include "NuevaUi.h"
#include <thread>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <dbghelp.h>
 #pragma comment (lib, "dbghelp.lib")
 #undef near
 #undef far
#endif
#include <cstdio>
#include <functional>
#include <set>

namespace
{
juce::File writePluck (const juce::File& dir)
{
    constexpr double sr = 48000.0;
    juce::AudioBuffer<float> b (2, (int) (2.0 * sr));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / sr;
        const double env = t < 0.003 ? t / 0.003 : 0.25 * std::exp (-(t - 0.003) * 1.2) + 0.75 * std::exp (-(t - 0.003) / 0.08);
        double v = 0.0;
        for (int h = 1; h <= 8; ++h)
            v += std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * h * t) / h;
        b.setSample (0, i, (float) (0.4 * env * v));
        b.setSample (1, i, (float) (0.4 * env * v));
    }

    auto file = dir.getChildFile ("Pluck A3.wav");
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    juce::WavAudioFormat wav;
    if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24)))
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return file;
}

template <typename T>
T* findChild (juce::Component& root)
{
    if (auto* t = dynamic_cast<T*> (&root))
        return t;
    for (auto* c : root.getChildren())
        if (auto* t = findChild<T> (*c))
            return t;
    return nullptr;
}


#if JUCE_WINDOWS
// The stack of a crash, with the symbols of the .pdb (the explorador probe of 29-11-2026).
LONG WINAPI printCrash (EXCEPTION_POINTERS* info)
{
    SymSetOptions (SYMOPT_UNDNAME | SYMOPT_LOAD_LINES);
    SymInitialize (GetCurrentProcess(), nullptr, TRUE);
    CONTEXT ctx = *info->ContextRecord;
    STACKFRAME64 frame {};
    frame.AddrPC.Offset = ctx.Rip; frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = ctx.Rbp; frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = ctx.Rsp; frame.AddrStack.Mode = AddrModeFlat;
    std::fprintf (stderr, "%c=== EXCEPCION 0x%08lx ===%c", 10, info->ExceptionRecord->ExceptionCode, 10);
    for (int k = 0; k < 60 && StackWalk64 (IMAGE_FILE_MACHINE_AMD64, GetCurrentProcess(), GetCurrentThread(), &frame, &ctx, nullptr,
                                           SymFunctionTableAccess64, SymGetModuleBase64, nullptr); ++k)
    {
        alignas (SYMBOL_INFO) char buf[sizeof (SYMBOL_INFO) + 512] {};
        auto* sym = reinterpret_cast<SYMBOL_INFO*> (buf);
        sym->SizeOfStruct = sizeof (SYMBOL_INFO);
        sym->MaxNameLen = 511;
        DWORD64 disp = 0;
        IMAGEHLP_LINE64 line {}; line.SizeOfStruct = sizeof (line); DWORD ld = 0;
        const bool named = SymFromAddr (GetCurrentProcess(), frame.AddrPC.Offset, &disp, sym);
        const bool lined = SymGetLineFromAddr64 (GetCurrentProcess(), frame.AddrPC.Offset, &ld, &line);
        std::fprintf (stderr, "  %s  %s:%lu%c", named ? sym->Name : "?", lined ? line.FileName : "", lined ? line.LineNumber : 0ul, 10);
    }
    std::fflush (stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

int failures = 0;

void check (bool ok, const juce::String& what, const juce::String& detail = {})
{
    std::printf ("[%s] %s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8(), detail.toRawUTF8());
    failures += ok ? 0 : 1;
}

void wait (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

template <typename Condition>
bool waitFor (Condition condition, int ms = 15000)
{
    for (int elapsed = 0; elapsed < ms && ! condition(); elapsed += 20)
        wait (20);
    return condition();
}

juce::MouseEvent mouseAt (juce::Component& c, juce::Point<float> pos, juce::Point<float> down, juce::ModifierKeys mods, int clicks = 1)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), pos, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                             &c, &c, now, down, now, clicks, pos != down);
}

// Controls the mouse can reach that would show no explanation.
// 16-12-2026: the interface is the Nueva only. The checks written for the seven tabs of the interface before ask for
// a tab by its old number; it is shown in the Nueva: SAMPLE and EDICIÓN on SONIDO (EDICIÓN with Editar on), FILTRO · MOD
// and MATRIZ on MOVIMIENTO, CHD · ARP · SEQ on GENERADOR, FX and STEP FX on FX. The tabs' component is the hidden one
// the panels were built on (only used to find the editor).
namespace OldTab { enum { TabSample, TabEdit, TabFilter, TabMatrix, TabArp, TabFx, TabStepFx, numTabs }; }
int nuevaPageOf (int oldTab)
{
    const int page[] { NuevaUi::Sonido, NuevaUi::Sonido, NuevaUi::Movimiento, NuevaUi::Movimiento, NuevaUi::Generador,
                       NuevaUi::Efectos, NuevaUi::Efectos };
    return page[juce::jlimit (0, 6, oldTab)];
}
void showTab (juce::Component* anywhere, int oldTab)
{
    auto* ed = anywhere != nullptr ? (dynamic_cast<ReanimaEditor*> (anywhere) != nullptr ? dynamic_cast<ReanimaEditor*> (anywhere)
                                                                                           : anywhere->findParentComponentOfClass<ReanimaEditor>())
                                   : nullptr;
    if (ed == nullptr || ed->nuevaUi() == nullptr)
        return;
    auto* n = ed->nuevaUi();
    n->setPage (nuevaPageOf (oldTab));
    n->setEditing (oldTab == OldTab::TabEdit);
    if (oldTab == OldTab::TabMatrix || oldTab == OldTab::TabFilter)
        n->showSidechain (false);
    wait (30);
}

void listUntipped (juce::Component& root, juce::StringArray& missing)
{
    for (auto* c : root.getChildren())
    {
        const bool control = dynamic_cast<juce::Slider*> (c) != nullptr || dynamic_cast<juce::ComboBox*> (c) != nullptr
                          || dynamic_cast<juce::Button*> (c) != nullptr;
        if (control && c->isVisible())
            if (auto* tip = dynamic_cast<juce::TooltipClient*> (c))
                if (tip->getTooltip().isEmpty())
                    missing.addIfNotAlreadyThere (c->getName().isNotEmpty() ? c->getName() : juce::String (typeid (*c).name()));
        listUntipped (*c, missing);
    }
}

void checkWaveform (ReanimaProcessor& proc, juce::AudioProcessorEditor& editor)
{
    auto* view = findChild<WaveformView> (editor);
    check (view != nullptr, "la forma de onda existe");
    const auto sample = proc.getSample();
    const float onsetValue = (float) (sample->onset / sample->length);
    const auto noKeys = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);

    // The area of the waveform, as WaveformView draws it.
    const auto area = view->getLocalBounds().toFloat().withTrimmedTop (26.0f).withTrimmedBottom (18.0f).reduced (10.0f, 4.0f);
    const float y = area.getCentreY();

    // Grab the marker where it is, away from the envelope handles, and drag it to the right.
    const float start = area.getX();
    const juce::Point<float> grab (start + 1.0f, y), target (start + 200.0f, y);
    view->mouseDown (mouseAt (*view, grab, grab, noKeys));
    view->mouseDrag (mouseAt (*view, target, grab, noKeys));
    view->mouseUp (mouseAt (*view, target, grab, juce::ModifierKeys()));
    const float dragged = proc.paramValue (P::StartPos);
    check (dragged > 0.02f, "arrastrar INICIO mueve el punto de inicio", juce::String (dragged * 100.0f, 2) + " %");

    // Double click on empty waveform places it; on the marker it goes back to the detected onset.
    const juce::Point<float> elsewhere (start + 100.0f, y);
    view->mouseDoubleClick (mouseAt (*view, elsewhere, elsewhere, noKeys, 2));
    const float placed = proc.paramValue (P::StartPos);
    check (placed > 0.0f && placed < dragged, "doble clic pone ahí el inicio", juce::String (placed * 100.0f, 2) + " %");

    view->mouseDoubleClick (mouseAt (*view, elsewhere, elsewhere, noKeys, 2));
    check (std::abs (proc.paramValue (P::StartPos) - onsetValue) < 1.0e-4f, "doble clic sobre INICIO vuelve al detectado",
           juce::String (proc.paramValue (P::StartPos) * 100.0f, 2) + " %");

    // The wheel zooms around the mouse; the start still lands where it is dropped.
    juce::MouseWheelDetails wheel {};
    wheel.deltaY = 0.6f;
    const juce::Point<float> near (start, y);      // zooming around the line keeps it in place
    view->mouseWheelMove (mouseAt (*view, near, near, juce::ModifierKeys()), wheel);
    check (view->getZoom() > 3.0f, "la rueda acerca la forma de onda", "x" + juce::String (view->getZoom(), 1));

    view->mouseDown (mouseAt (*view, grab, grab, noKeys));
    view->mouseDrag (mouseAt (*view, target, grab, noKeys));
    view->mouseUp (mouseAt (*view, target, grab, juce::ModifierKeys()));
    const float zoomed = proc.paramValue (P::StartPos);
    check (zoomed > onsetValue && zoomed < dragged * 0.5f, "con zoom, INICIO se mueve con más precisión",
           juce::String (zoomed * 100.0f, 3) + " % frente a " + juce::String (dragged * 100.0f, 2) + " %");

    view->zoomAround (0.0, 1.0f);
    view->mouseDoubleClick (mouseAt (*view, grab, grab, noKeys, 2));
}

// Controls that stick out of their panel or sit on top of each other.
void listLayoutFaults (juce::Component& root, juce::StringArray& faults)
{
    juce::Array<juce::Component*> shown;
    for (auto* c : root.getChildren())
    {
        if (! c->isVisible())
            continue;
        if (dynamic_cast<Knob*> (c) != nullptr || dynamic_cast<Choice*> (c) != nullptr || dynamic_cast<Toggle*> (c) != nullptr)
        {
            if (c->getWidth() < 30 || c->getHeight() < 20 || ! root.getLocalBounds().contains (c->getBounds()))
                faults.add ("tamaño " + c->getBounds().toString());
            for (auto* other : shown)
                if (c->getBounds().intersects (other->getBounds()))
                    faults.add ("solapados " + c->getBounds().toString() + " y " + other->getBounds().toString());
            shown.add (c);
        }
        listLayoutFaults (*c, faults);
    }
}

void checkLayout (ReanimaProcessor& proc, juce::AudioProcessorEditor& editor, juce::TabbedComponent& tabs)
{
    auto* engine = proc.apvts.getParameter ("engine");
    juce::StringArray faults;
    for (const float value : { 1.0f, 0.0f })
    {
        engine->setValueNotifyingHost (value);
        wait (100);
        for (int t = 0; t < tabs.getNumTabs(); ++t)
        {
            showTab (&tabs, t);
            wait (50);
            listLayoutFaults (editor, faults);
        }
    }
    engine->setValueNotifyingHost (1.0f);
    showTab (&tabs, 0);
    wait (100);
    check (faults.isEmpty(), "ningún control se sale de su panel ni se solapa", faults.joinIntoString (", "));

    // 06-12-2026: the seven tabs fit before A/B (they share the row)
    const auto& bar = tabs.getTabbedButtonBar();
    const auto* last = bar.getTabButton (bar.getNumTabs() - 1);
    int abLeft = 1 << 20;
    std::function<void (juce::Component&)> findA = [&] (juce::Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (auto* b = dynamic_cast<juce::TextButton*> (ch); b != nullptr && b->getButtonText() == "A" && b->isVisible())
                abLeft = std::min (abLeft, b->getScreenX());
            findA (*ch);
        }
    };
    findA (editor);
    const int tabsRight = last != nullptr ? last->getScreenBounds().getRight() : 0;
    check (last != nullptr && tabsRight + 4 <= abLeft, "las pestañas caben antes de A/B",
           juce::String (tabsRight) + " / " + juce::String (abLeft));
}

void checkMeter (ReanimaProcessor& proc, juce::AudioProcessorEditor& editor)
{
    auto* meter = findChild<OutputMeter> (editor);
    check (meter != nullptr, "el vúmetro existe");

    juce::AudioBuffer<float> buffer (2, 512);
    float peak = 0.0f;
    double squares = 0.0;
    proc.takeMeterReading();
    for (int b = 0; b < 40; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 57, 1.0f), 0);
        proc.processBlock (buffer, midi);
        peak = std::max (peak, buffer.getMagnitude (0, 0, 512));     // left channel only
        for (int i = 0; i < 512; ++i)
            squares += (double) buffer.getSample (0, i) * buffer.getSample (0, i);
    }

    const auto reading = proc.takeMeterReading();
    // 17-12-2026: the meter reads what leaves (after MASTER): its true peak is the output's sample peak or a little
    // more (between the samples), and its mean square is the output's.
    const double rms = std::sqrt (squares / (40 * 512));
    check (reading.peak[0] >= peak * 0.9999f && reading.peak[0] <= peak * 1.12f
               && std::abs (std::sqrt (reading.meanSquare[0]) - rms) < 0.01 * rms && reading.samples == 40 * 512,
           "el vúmetro lee lo que sale (después de MASTER): pico real y RMS de la salida",
           juce::String (reading.peak[0], 4) + " / " + juce::String (peak, 4) + ", RMS " + juce::String (std::sqrt (reading.meanSquare[0]), 4) + " / " + juce::String (rms, 4));
    check (reading.meanSquare[0] > 0.0f && std::sqrt (reading.meanSquare[0]) <= reading.peak[0], "el nivel medio está por debajo del pico");
    check (proc.takeMeterReading().peak[0] == 0.0f, "una lectura vacía la medida");

    wait (1500);
    const float idle = meter->vuDb (0);
    check (idle <= -59.0f, "sin audio el vúmetro baja", juce::String (idle, 1) + " dB");
}

void checkTooltips (ReanimaProcessor& proc, juce::AudioProcessorEditor& editor, juce::TabbedComponent& tabs)
{
    juce::StringArray missing;
    auto* engine = proc.apvts.getParameter ("engine");
    for (const float value : { 1.0f, 0.0f })
    {
        engine->setValueNotifyingHost (value);
        wait (100);
        for (int t = 0; t < tabs.getNumTabs(); ++t)
        {
            showTab (&tabs, t);
            listUntipped (editor, missing);
        }
    }
    engine->setValueNotifyingHost (1.0f);

    // Every effect shows different controls (the FX page is there while its tab is open).
    showTab (&tabs, OldTab::TabFx);
    wait (100);
    auto* page = findChild<FxPage> (editor);
    if (page == nullptr)
    {
        check (false, "la página FX existe");
        return;
    }
    for (int type = 1; type < Fx::NumTypes; ++type)
    {
        proc.setFxSlotType (2, type);
        page->select (2);
        wait (150);
        listUntipped (*page, missing);
    }
    proc.setFxSlotType (2, Fx::Empty);
    check (missing.isEmpty(), "todos los controles tienen tooltip", missing.joinIntoString (", "));
}

void checkState (ReanimaProcessor& proc, const juce::File& sampleFile)
{
    juce::MemoryBlock state;
    auto t0 = juce::Time::getMillisecondCounterHiRes();
    proc.getStateInformation (state);
    const double saveMs = juce::Time::getMillisecondCounterHiRes() - t0;

    ReanimaProcessor second;
    second.prepareToPlay (96000.0, 256);
    t0 = juce::Time::getMillisecondCounterHiRes();
    second.setStateInformation (state.getData(), (int) state.getSize());
    const double openMs = juce::Time::getMillisecondCounterHiRes() - t0;
    check (waitFor ([&] { return second.getSample() != nullptr && ! second.isLoading(); }), "el estado guardado recupera el sample");
    const double readyMs = juce::Time::getMillisecondCounterHiRes() - t0;
    check (saveMs < 50.0 && openMs < 50.0, "guardar y abrir no bloquean",
           juce::String (saveMs, 1) + " ms al guardar, " + juce::String (openMs, 1) + " ms al abrir, sonando en " + juce::String (readyMs, 0) + " ms ("
           + juce::String ((int) state.getSize() / 1024) + " KB)");

    juce::String different;
    for (int i = 0; i < P::Count; ++i)
        if (std::abs (proc.paramValue (i) - second.paramValue (i)) > 1.0e-6f)
            different << P::defs()[(size_t) i].id << " ";
    check (different.isEmpty(), "el estado guardado recupera los parámetros", different);

    // A project from an earlier version: "Inicio" counted from the onset to the end of the sound.
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        xml->removeAttribute ("stateVersion");
        for (auto* e : xml->getChildIterator())
            if (e->getStringAttribute ("id") == "startPos")
                e->setAttribute ("value", 0.5);
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*xml, old);

        ReanimaProcessor third;
        third.prepareToPlay (44100.0, 512);
        third.setStateInformation (old.getData(), (int) old.getSize());
        check (waitFor ([&] { return third.getSample() != nullptr && ! third.isLoading(); }), "abre un proyecto antiguo");
        const auto s = third.getSample();
        const float expected = (float) ((s->onset + 0.5 * (s->usableEnd - s->onset)) / s->length);
        check (std::abs (third.paramValue (P::StartPos) - expected) < 1.0e-3f, "convierte el inicio de un proyecto antiguo",
               juce::String (third.paramValue (P::StartPos), 3) + " (esperado " + juce::String (expected, 3) + ")");
    }

    // Up to 0.5 the engines had other letters: each old project keeps the engine it had.
    {
        const int oldOrder[] = { P::EngineReenvelope, P::EngineHybrid, P::EngineResynth, P::EngineRebuild, P::EngineGranular };
        bool all = true;
        for (int old = 0; old < 5; ++old)
        {
            auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
            xml->setAttribute ("stateVersion", 2);
            for (auto* e : xml->getChildIterator())
                if (e->getStringAttribute ("id") == "engine")
                    e->setAttribute ("value", old);
            juce::MemoryBlock block;
            juce::AudioProcessor::copyXmlToBinary (*xml, block);
            ReanimaProcessor fourth;
            fourth.setStateInformation (block.getData(), (int) block.getSize());
            all = all && (int) fourth.paramValue (P::Engine) == oldOrder[old];
        }
        check (all, "los proyectos de la 0.5 conservan su motor con las letras nuevas");
    }

    // On another computer the file is not there: the sample inside the project plays the same.
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        check (xml->getStringAttribute ("sampleAudio").length() > 1000, "el proyecto lleva el sample dentro",
               juce::String (xml->getStringAttribute ("sampleAudio").length() / 1024) + " KB");
        xml->setAttribute ("samplePath", sampleFile.getSiblingFile ("en otro ordenador.wav").getFullPathName());
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (*xml, block);
        ReanimaProcessor elsewhere;
        elsewhere.prepareToPlay (44100.0, 512);
        elsewhere.setStateInformation (block.getData(), (int) block.getSize());
        check (waitFor ([&] { return elsewhere.getSample() != nullptr && ! elsewhere.isLoading(); }) && ! elsewhere.sampleIsMissing()
                   && elsewhere.getSample()->length == proc.getSample()->length && elsewhere.getSample()->name == proc.getSample()->name,
               "sin el archivo original, el proyecto abre con su sample");
    }

    // An old project without the sample inside, whose file was moved: keeps the path, says so, and survives.
    {
        const auto moved = sampleFile.getSiblingFile ("no existe.wav");
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        xml->removeAttribute ("sampleAudio");
        xml->setAttribute ("samplePath", moved.getFullPathName());
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (*xml, block);

        ReanimaProcessor fourth;
        fourth.prepareToPlay (48000.0, 512);
        fourth.setStateInformation (block.getData(), (int) block.getSize());
        check (waitFor ([&] { return ! fourth.isLoading(); }), "un sample que falta no bloquea el proyecto");
        check (fourth.sampleIsMissing(), "avisa de que falta el archivo", fourth.sampleFileName());

        juce::MemoryBlock again;
        fourth.getStateInformation (again);
        auto saved = juce::AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize());
        check (saved->getStringAttribute ("samplePath") == moved.getFullPathName(), "al volver a guardar conserva la ruta");
    }
}

void checkPresets (ReanimaProcessor& proc, const juce::File& folder)
{
    folder.deleteRecursively();
    proc.setPresetFolder (folder);
    auto* gain = proc.apvts.getParameter ("sampleGain");
    gain->setValueNotifyingHost (gain->convertTo0to1 (6.0f));
    check (proc.savePreset ("Prueba / 1"), "guarda un preset");
    check (proc.getPresets().size() == 1 && proc.getPresetName() == "Prueba 1", "aparece en la lista con un nombre válido", proc.getPresetName());

    gain->setValueNotifyingHost (gain->convertTo0to1 (-12.0f));
    check (proc.loadPreset (proc.getPresets()[0]), "abre el preset");
    check (std::abs (proc.paramValue (P::SampleGain) - 6.0f) < 0.01f, "el preset recupera los mandos", juce::String (proc.paramValue (P::SampleGain), 2));
    check (waitFor ([&] { return proc.getSample() != nullptr && ! proc.isLoading(); }), "el preset recupera el sample");
    gain->setValueNotifyingHost (gain->convertTo0to1 (0.0f));
    folder.deleteRecursively();
}

// Every factory template keeps the sample, sounds, and stays at a sane level.
void checkFactory (const juce::File& sampleFile)
{
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    const auto sample = p.getSample();
    const int count = (int) Factory::presets().size();
    juce::String report;
    bool allGood = true;

    for (int i = 0; i < count; ++i)
    {
        p.applyFactoryPreset (i);
        wait (30);
        // A preset that needs the sample analysed again (another engine, or the other way round) is played
        // once that is done, as one does after choosing it.
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        if (! waitFor ([&] { return ! p.isLoading(); }))
            std::printf ("   fabrica %d (%s): sigue cargando tras 15 s\n", i, Factory::presets()[(size_t) i].name);
        if (i % 25 == 0)
            std::printf ("   fabrica %d/%d (%.1f s esperando)\n", i, count, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0);
        std::fflush (stdout);
        wait (30);
        juce::AudioBuffer<float> buf (2, 512);
        float peak = 0.0f;
        bool finite = true;
        // Some presets take seconds to rise (slow attacks, drones): a note of six seconds, nine of sound.
        for (int b = 0; b < (int) (9.0 * 48000 / 512); ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.9f), 0);
            if (b == (int) (6.0 * 48000 / 512))
                midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            p.processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int s = 0; s < 512; ++s)
                    finite = finite && std::isfinite (buf.getSample (ch, s));
            peak = std::max (peak, buf.getMagnitude (0, 512));
        }
        // Another engine may analyse the sample again: the same sample, a new object.
        waitFor ([&] { return ! p.isLoading(); });
        bool good = finite && peak > 0.003f && peak < 1.0f && p.getSample()->length == sample->length && p.getSample()->name == sample->name
                       && p.getPresetName() == ReanimaProcessor::factoryPresetName (i);
        // Saved with a project and opened again: every parameter (effects and buses too) comes back.
        bool restored = true;
        {
            juce::MemoryBlock saved;
            p.getStateInformation (saved);
            ReanimaProcessor q;
            q.setStateInformation (saved.getData(), (int) saved.getSize());
            for (int k = 0; k < P::Count; ++k)
                if (std::abs (q.paramValue (k) - p.paramValue (k)) > 1.0e-5f * std::max (1.0f, std::abs (p.paramValue (k))))
                {
                    if (restored)
                        std::printf ("   %s: %s %.6f -> %.6f\n", Factory::presets()[(size_t) i].name, P::defs()[(size_t) k].id,
                                     p.paramValue (k), q.paramValue (k));
                    restored = false;
                }
        }
        good = good && restored;
        allGood = allGood && good;
        report << P::u8 (Factory::presets()[(size_t) i].name) << " " << juce::String (juce::Decibels::gainToDecibels (peak), 1) << " dB"
               << (good ? "" : (restored ? " (MAL)" : " (NO SE RECUPERA)")) << ";  ";
    }
    check (allGood, "los presets de fábrica conservan el sample, suenan y se recuperan al guardar", report);
}

// Undo and redo: a knob turned by hand, a factory preset, a sample loaded; automation is not a step.
void checkHistory (const juce::File& sampleFile)
{
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    wait (400);
    auto* cutoff = p.apvts.getParameter ("fltFreq");
    const float before = p.paramValue (P::FltFreq);

    cutoff->beginChangeGesture();
    cutoff->setValueNotifyingHost (0.8f);
    cutoff->endChangeGesture();
    wait (500);
    const float turned = p.paramValue (P::FltFreq);
    check (p.canUndo() && p.undo() && std::abs (p.paramValue (P::FltFreq) - before) < 0.01f, "Deshacer devuelve un mando movido a mano");
    check (p.redo() && std::abs (p.paramValue (P::FltFreq) - turned) < 0.01f, "Rehacer lo vuelve a mover");

    p.apvts.getParameter ("stereoWidth")->setValueNotifyingHost (0.9f);     // automation: no gesture
    wait (500);
    p.undo();
    check (std::abs (p.paramValue (P::FltFreq) - before) < 0.01f && p.paramValue (P::Width) > 120.0f,
           "la automatización del host no es un paso de deshacer");

    const int engineBefore = (int) p.paramValue (P::Engine);
    int drone = 0;
    for (int i = 0; i < (int) Factory::presets().size(); ++i)
        if (juce::String (Factory::presets()[(size_t) i].name) == "Drone eterno")
            drone = i;
    p.applyFactoryPreset (drone);
    wait (500);
    waitFor ([&] { return ! p.isLoading(); });
    wait (300);
    check ((int) p.paramValue (P::Engine) == P::EngineDrone && p.undo() && (int) p.paramValue (P::Engine) == engineBefore,
           "un preset de fábrica se deshace de una vez");

    const int length = p.getSample()->length;
    p.edit (ReanimaProcessor::Edit::Trim, 0, length / 2);
    waitFor ([&] { return ! p.isLoading(); });
    wait (400);
    check (p.getSample()->length == length / 2 && p.undo() && waitFor ([&] { return ! p.isLoading() && p.getSample()->length == length; }),
           "una edición del sample está en el mismo historial");
}

void checkEditing (const juce::File& sampleFile)
{
    using E = ReanimaProcessor::Edit;
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    const auto settle = [&] { return waitFor ([&] { return ! p.isLoading() && p.getSample() != nullptr; }); };
    const int n = p.getSample()->length;
    const auto original = p.getSample();

    check (p.edit (E::Trim, n / 4, n / 2) && settle() && p.getSample()->length == n / 4, "Recortar deja sólo la selección",
           juce::String (p.getSample()->length) + " muestras");
    check (std::abs (p.getSample()->audio.getSample (0, 0) - original->audio.getSample (0, n / 4)) < 1.0e-6f, "lo recortado es lo seleccionado");
    check (p.isEdited() && p.canUndo(), "el sample queda editado y se puede deshacer");

    check (p.undo() && settle() && p.getSample()->length == n, "Deshacer vuelve al sample entero");
    check (p.redo() && settle() && p.getSample()->length == n / 4, "Rehacer repite el recorte");
    p.undo();
    settle();

    p.copyAudio (0, 1000);
    check (p.edit (E::Paste, n, n) && settle() && p.getSample()->length == n + 1000, "Pegar inserta lo copiado al final");
    check (std::abs (p.getSample()->audio.getSample (0, n + 10) - original->audio.getSample (0, 10)) < 1.0e-6f, "lo pegado es lo copiado");
    check (p.edit (E::Delete, n, n + 1000) && settle() && p.getSample()->length == n, "Borrar lo quita");

    check (p.edit (E::Silence, 0, 2000) && settle() && p.getSample()->audio.getMagnitude (0, 0, 2000) == 0.0f, "Silencio deja ceros");
    check (p.edit (E::Gain, 2000, n, -6.0f) && settle(), "Ganancia sobre la selección");
    const float ratio = p.getSample()->audio.getSample (0, 5000) / original->audio.getSample (0, 5000);
    check (std::abs (ratio - 0.501f) < 0.01f, "-6 dB es la mitad", juce::String (ratio, 3));

    // The edited audio goes with the project and comes back without the original file.
    juce::MemoryBlock state;
    p.getStateInformation (state);
    ReanimaProcessor second;
    second.prepareToPlay (48000.0, 512);
    second.setStateInformation (state.getData(), (int) state.getSize());
    check (waitFor ([&] { return second.getSample() != nullptr && ! second.isLoading(); }), "el proyecto recupera el sample editado");
    const auto back = second.getSample();
    float worst = 0.0f;
    for (int i = 0; i < n; ++i)
        worst = std::max (worst, std::abs (back->audio.getSample (0, i) - p.getSample()->audio.getSample (0, i)));
    check (back->length == n && worst < 1.0e-5f && second.isEdited(), "el audio editado vuelve igual (24 bit)",
           juce::String (state.getSize() / 1024) + " KB de estado, error " + juce::String (worst, 7));
}

// The demonstration sample: a new, empty instance gets it; a project being opened, with or without a
// sample of its own, never does; neither does an instance whose state comes while the demo is analysed.
void checkDemo (const juce::File& sampleFile)
{
    const auto demo = juce::String::fromUTF8 (ReanimaProcessor::demoName);
    const auto settle = [] (ReanimaProcessor& p, int ms)
    {
        for (int t = 0; t < ms; t += 50)
        {
            wait (50);
            if (t > 600 && ! p.isLoading())
                break;
        }
    };
    {
        ReanimaProcessor p;
        p.prepareToPlay (48000.0, 512);
        settle (p, 8000);
        const auto s = p.getSample();
        check (s != nullptr && s->name == demo, "una instancia nueva y vacía empieza con el sample de demostración",
               s != nullptr ? s->name : juce::String ("sin sample"));
        // It plays.
        juce::AudioBuffer<float> b (2, 512);
        float peak = 0.0f;
        for (int k = 0; k < 40; ++k)
        {
            juce::MidiBuffer midi;
            if (k == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
            p.processBlock (b, midi);
            peak = std::max (peak, b.getMagnitude (0, 512));
        }
        check (peak > 0.01f, "el sample de demostración suena", juce::String (peak, 3));
        // Saved and opened again: the demo comes back from the project, as any sample would.
        juce::MemoryBlock saved;
        p.getStateInformation (saved);
        ReanimaProcessor q;
        q.setStateInformation (saved.getData(), (int) saved.getSize());
        settle (q, 8000);
        check (q.getSample() != nullptr && q.getSample()->name == demo, "un proyecto guardado con la demo la recupera");
    }
    {
        ReanimaProcessor source;
        source.loadSampleNow (sampleFile);
        juce::MemoryBlock saved;
        source.getStateInformation (saved);
        ReanimaProcessor p;
        p.setStateInformation (saved.getData(), (int) saved.getSize());
        settle (p, 8000);
        wait (1500);
        const auto s = p.getSample();
        check (s != nullptr && s->name != demo, "un proyecto con su sample se abre con el suyo, no con la demo",
               s != nullptr ? s->name : juce::String ("sin sample"));
    }
    juce::MemoryBlock empty;
    {
        ReanimaProcessor e;
        e.getStateInformation (empty);
    }
    {
        ReanimaProcessor p;
        p.setStateInformation (empty.getData(), (int) empty.getSize());
        wait (2500);
        check (p.getSample() == nullptr && ! p.isLoading(), "un proyecto guardado sin sample sigue sin sample");
    }
    {
        // The state arrives while the demo is being analysed.
        ReanimaProcessor p;
        for (int t = 0; t < 3000 && ! p.isLoading(); t += 10)
            wait (10);
        const bool wasLoading = p.isLoading();
        p.setStateInformation (empty.getData(), (int) empty.getSize());
        wait (3000);
        check (wasLoading && p.getSample() == nullptr && ! p.isLoading(), "un proyecto que llega mientras se analiza la demo la descarta");
    }
}

// Changing from engine A to B, C or D completes the analysis in the background; when it arrives, the
// notes that sound go on (they finish with the analysis they started with) and the old one is let go.
void checkEngineSwitch (const juce::File& sampleFile)
{
    for (const int target : { P::EngineReenvelope, P::EngineResynth, P::EngineHybrid })
    {
        ReanimaProcessor p;
        p.prepareToPlay (48000.0, 256);
        p.loadSampleNow (sampleFile);
        const auto before = p.getSample();
        const auto set = [&] (const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
        set ("sustainType", 1.0f);
        set ("ampR", 3000.0f);
        juce::AudioBuffer<float> b (2, 256);
        float quietest = 1.0f, beforeArrival = 0.0f;
        bool arrived = false;
        int afterArrival = 0;
        for (int k = 0; k < 3000 && afterArrival < 60; ++k)
        {
            juce::MidiBuffer midi;
            if (k == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.9f), 0);
            if (k == 20)
                set ("engine", (float) target);
            p.processBlock (b, midi);
            const float level = b.getMagnitude (0, 256);
            if (arrived)
            {
                quietest = std::min (quietest, level);
                ++afterArrival;
            }
            else
                beforeArrival = level;
            // Time for the analysis to finish while the note still sounds (in a host it takes a second or two
            // of playing).
            wait (k > 20 && ! arrived ? 15 : 0);
            if (! arrived && p.getSample() != before && p.getSample() != nullptr && p.getSample()->forAllEngines)
            {
                arrived = true;
                std::printf ("   análisis completo en el bloque %d, nivel %.1f dB\n", k, juce::Decibels::gainToDecibels (beforeArrival));
            }
        }
        quietest = beforeArrival > 1.0e-3f ? quietest / beforeArrival : 0.0f;
        // The note ends; the old analysis is let go.
        {
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            p.processBlock (b, midi);
        }
        // (7 s: the note keeps engine A, whose release of 3 s takes some 5 s to reach -100 dB)
        for (int k = 0; k < (int) (7.0 * 48000 / 256); ++k)
        {
            juce::MidiBuffer none;
            p.processBlock (b, none);
            if (k % 16 == 0)
                wait (1);
        }
        wait (300);
        check (arrived && quietest > 0.1f && ! p.engine.previousInUse.load(),
               "cambiar del motor A al " + juce::String::charToString ((juce::juce_wchar) ('A' + target))
                   + " no corta la nota que suena y libera el análisis anterior",
               "tras llegar el análisis, el bloque más bajo a " + juce::String (juce::Decibels::gainToDecibels (quietest), 1) + " dB del anterior");
    }
}

// The dice: every roll sounds, does not clip, keeps the CPU low, changes the sound, and is one step of the
// history. Snap a C pinned by the user stays through the dice, presets and saving; unpinned, presets decide.
void checkDiceAndSnap (const juce::File& sampleFile)
{
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    wait (300);
    juce::String bad;
    std::set<int> engines;
    double worstLoad = 0.0;
    int rolls = 20;
    for (int k = 0; k < rolls; ++k)
    {
        std::vector<float> before;
        for (int i = 0; i < P::Count; ++i)
            before.push_back (p.paramValue (i));
        p.randomize();
        if (k == 2)
        {
            // Two quick rolls, the first one's analysis still running: the second is undone alone.
            for (int i = 0; i < P::Count; ++i)
                before[(size_t) i] = p.paramValue (i);
            p.randomize();
        }
        std::vector<float> rolled;
        for (int i = 0; i < P::Count; ++i)
            rolled.push_back (p.paramValue (i));
        waitFor ([&] { return ! p.isLoading(); });
        wait (300);
        for (int i = 0; i < P::Count; ++i)
            if (std::abs (p.paramValue (i) - rolled[(size_t) i]) > 1.0e-4f * std::max (1.0f, std::abs (rolled[(size_t) i])))
                std::printf ("   tras el dado cambia solo: %s %.4f -> %.4f\n", P::defs()[(size_t) i].id, rolled[(size_t) i], p.paramValue (i));
        engines.insert ((int) p.paramValue (P::Engine));
        juce::AudioBuffer<float> b (2, 512);
        float peak = 0.0f;
        bool finite = true;
        for (int blk = 0; blk < (int) (3.0 * 48000 / 512); ++blk)
        {
            juce::MidiBuffer midi;
            if (blk == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
            if (blk == (int) (2.0 * 48000 / 512))
                midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            p.processBlock (b, midi);
            worstLoad = std::max (worstLoad, (juce::Time::getMillisecondCounterHiRes() - t0) / (1000.0 * 512 / 48000));
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 512; ++i)
                    finite = finite && std::isfinite (b.getSample (c, i));
            peak = std::max (peak, b.getMagnitude (0, 512));
        }
        if (! finite || peak < 0.003f || peak > 1.0f)
            bad << "tirada " << k << ": pico " << juce::String (peak, 3) << (finite ? "" : " no finito") << "; ";
        // Undo brings back what there was.
        if (k == 2)
        {
            p.serviceMessageThread();
            wait (400);
            p.serviceMessageThread();
            bool same = p.undo();
            std::printf ("   deshacer: %s\n", same ? "hecho" : "no había paso");
            for (int i = 0; i < P::FxSlotBase && same; ++i)
            {
                same = std::abs (p.paramValue (i) - before[(size_t) i]) <= 1.0e-4f * std::max (1.0f, std::abs (before[(size_t) i]));
                if (! same)
                    std::printf ("   distinto: %s %.4f -> %.4f\n", P::defs()[(size_t) i].id, before[(size_t) i], p.paramValue (i));
            }
            check (same, "Deshacer recupera el sonido de antes del dado");
            p.redo();
        }
    }
    check (bad.isEmpty() && engines.size() >= 4 && worstLoad < 0.8,
           "el dado da sonidos que suenan, sin saturar ni sobrecargar, y variados",
           juce::String ((int) engines.size()) + " motores distintos en " + juce::String (rolls) + " tiradas, peor bloque "
               + juce::String (100.0 * worstLoad, 0) + " % del tiempo real; " + bad);

    // Snap a C pinned.
    p.setSnapPreference (true);
    bool held = true;
    for (int i = 0; i < 6; ++i)
    {
        p.applyFactoryPreset (i * 7 % (int) Factory::presets().size());
        held = held && p.paramValue (P::SnapC) > 0.5f;
        p.randomize();
        held = held && p.paramValue (P::SnapC) > 0.5f;
    }
    juce::MemoryBlock saved;
    p.getStateInformation (saved);
    ReanimaProcessor q;
    q.setStateInformation (saved.getData(), (int) saved.getSize());
    held = held && q.paramValue (P::SnapC) > 0.5f && q.snapPinned();
    check (held, "Snap a C activado se mantiene con presets, el dado y al guardar el proyecto");

    // Unpinned: each preset decides again (Bajo sinte turns it on, Fiel al sample does not).
    p.setSnapPreference (false);
    int bass = 0;
    for (int i = 0; i < (int) Factory::presets().size(); ++i)
        if (juce::String (Factory::presets()[(size_t) i].name) == "Bajo sinte")
            bass = i;
    p.applyFactoryPreset (bass);
    const bool bassOn = p.paramValue (P::SnapC) > 0.5f;
    p.applyFactoryPreset (0);
    check (bassOn && p.paramValue (P::SnapC) < 0.5f, "Snap a C desactivado: cada preset vuelve a decidir");
    waitFor ([&] { return ! p.isLoading(); });
}

// The welcome tour is the instance's: it opens once in a new one, and once closed it stays closed in that
// instance through the window reopening, presets, saving and reopening the project; another new instance
// shows it again, and the help opens it on demand.
void checkWelcome()
{
    ReanimaProcessor proc;      // its own instances: the shared one keeps its state for the checks after this
    proc.prepareToPlay (48000.0, 512);
    ReanimaEditor::offerWelcome = true;
    const bool neverWas = ReanimaEditor::welcomeNever();
    ReanimaEditor::setWelcomeNever (false);
    bool offered = false;
    const auto opensIn = [&offered] (ReanimaProcessor& p, bool tickNever = false)
    {
        std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
        wait (900);
        auto* ed = dynamic_cast<ReanimaEditor*> (e.get());
        auto& g = ed->getGuide();
        const bool running = g.isRunning() && g.tourName() == "Bienvenida" && g.stepCount() >= 10;
        if (running)
        {
            offered = g.dontShowButton().isVisible();
            g.dontShowButton().setToggleState (tickNever, juce::dontSendNotification);
            g.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        }
        return running;
    };
    const bool opened = opensIn (proc);
    const bool marked = proc.welcomeShown();
    const bool quietAgain = ! opensIn (proc);
    // A preset does not bring the flag back, nor take it away.
    proc.applyFactoryPreset (3);
    const auto presetFile = proc.getPresetFolder().getChildFile (juce::String ("Prueba tour") + ReanimaProcessor::presetExtension);
    proc.savePreset ("Prueba tour");
    const bool presetKeeps = proc.welcomeShown() && ! opensIn (proc);
    bool presetClean = false;
    if (auto xml = juce::XmlDocument::parse (presetFile))
        presetClean = ! xml->hasAttribute ("welcomeShown");
    // The project reopened (and the track duplicated): the instance already had its tour.
    juce::MemoryBlock state;
    proc.getStateInformation (state);
    ReanimaProcessor reopened;
    reopened.prepareToPlay (48000.0, 512);
    reopened.setStateInformation (state.getData(), (int) state.getSize());
    waitFor ([&] { return ! reopened.isLoading(); });
    const bool projectQuiet = ! opensIn (reopened);
    // The preset saved by a marked instance opens quiet in it, and does not mark a new one.
    ReanimaProcessor other;
    other.prepareToPlay (48000.0, 512);
    other.loadPreset (presetFile);
    waitFor ([&] { return ! other.isLoading(); });
    const bool presetDoesNotMark = ! other.welcomeShown();
    const bool newInstance = opensIn (other);
    presetFile.deleteFile();
    // "No volver a mostrar" ticked in one instance: a new instance does not open it; the ? still does.
    ReanimaProcessor third;
    third.prepareToPlay (48000.0, 512);
    opensIn (third, true);
    const bool neverSaved = ReanimaEditor::welcomeNever();
    ReanimaProcessor fourth;
    fourth.prepareToPlay (48000.0, 512);
    const bool neverQuiet = ! opensIn (fourth);
    bool onDemand = false;
    {
        std::unique_ptr<juce::AudioProcessorEditor> e (fourth.createEditor());
        wait (900);
        auto* ed = dynamic_cast<ReanimaEditor*> (e.get());
        ed->startWelcome();
        onDemand = ed->getGuide().isRunning() && ed->getGuide().dontShowButton().isVisible();
        ed->getGuide().stop();
    }
    ReanimaEditor::setWelcomeNever (neverWas);
    ReanimaEditor::offerWelcome = false;
    check (opened && offered && marked && quietAgain && presetKeeps && presetClean && projectQuiet && presetDoesNotMark && newInstance
               && neverSaved && neverQuiet && onDemand,
           "el tour de bienvenida es de cada instancia: cerrado no vuelve (ventana, presets, proyecto); otra instancia nueva lo muestra; "
           "«no volver a mostrar» lo apaga en todas y el ? lo abre",
           juce::String (opened ? "abre " : "NO ABRE ") + (marked ? "marca " : "NO MARCA ") + (quietAgain ? "calla " : "REPITE ")
               + (presetKeeps ? "preset ok " : "PRESET LO REABRE ") + (presetClean ? "preset limpio " : "PRESET LO GUARDA ")
               + (projectQuiet ? "proyecto ok " : "PROYECTO LO REABRE ") + (presetDoesNotMark ? "no marca otra " : "MARCA OTRA ")
               + (newInstance ? "nueva abre " : "NUEVA NO ABRE ") + (offered ? "casilla " : "SIN CASILLA ")
               + (neverSaved && neverQuiet ? "nunca más ok " : "NUNCA MÁS FALLA ") + (onDemand ? "a demanda" : "NO A DEMANDA"));
}

// MPE in every engine: two notes on two channels. Bending one by +12 semitones on its own channel sounds like
// playing it an octave up while the other stays (spectra compared with the same notes played plainly);
// pressure on one channel makes that note louder; timbre (CC74) makes it brighter.
void checkMpe (const juce::File& sampleFile)
{
    juce::String report;
    bool allGood = true;
    for (int engine = 0; engine < 6; ++engine)
    {
        const auto play = [&] (std::function<void (juce::MidiBuffer&)> before, int noteA, int noteB, int chA, int chB)
        {
            ReanimaProcessor p;
            p.prepareToPlay (48000.0, 512);
            p.loadSampleNow (sampleFile);
            auto* e = p.apvts.getParameter ("engine");
            e->setValueNotifyingHost (e->convertTo0to1 ((float) engine));
            auto* st = p.apvts.getParameter ("sustainType");
            st->setValueNotifyingHost (1.0f);
            waitFor ([&] { return ! p.isLoading(); });
            wait (200);
            waitFor ([&] { return ! p.isLoading(); });
            juce::AudioBuffer<float> b (2, 512), all (2, 512 * 140);
            for (int k = 0; k < 140; ++k)
            {
                juce::MidiBuffer midi;
                if (k == 0)
                {
                    before (midi);
                    midi.addEvent (juce::MidiMessage::noteOn (chA, noteA, 0.8f), 1);
                    midi.addEvent (juce::MidiMessage::noteOn (chB, noteB, 0.8f), 2);
                }
                p.processBlock (b, midi);
                for (int c = 0; c < 2; ++c)
                    all.copyFrom (c, k * 512, b, c, 0, 512);
            }
            return all;
        };
        // Average magnitude spectrum (1/6 octave bands, 60 Hz - 16 kHz) of the held part.
        const auto bands = [] (const juce::AudioBuffer<float>& a)
        {
            constexpr int order = 13, size = 1 << order;
            juce::dsp::FFT fft (order);
            std::vector<float> acc (size / 2, 0.0f), buf ((size_t) size * 2);
            for (int start = 48000; start + size < a.getNumSamples(); start += size / 2)
            {
                std::fill (buf.begin(), buf.end(), 0.0f);
                for (int i = 0; i < size; ++i)
                    buf[(size_t) i] = 0.5f * (a.getSample (0, start + i) + a.getSample (1, start + i))
                                    * (0.5f - 0.5f * std::cos (6.2831853f * (float) i / (float) size));
                fft.performFrequencyOnlyForwardTransform (buf.data());
                for (int k = 0; k < size / 2; ++k)
                    acc[(size_t) k] += buf[(size_t) k] * buf[(size_t) k];
            }
            std::vector<float> out;
            for (double lo = 60.0; lo < 16000.0; lo *= std::pow (2.0, 1.0 / 6.0))
            {
                double e = 0.0;
                for (int k = (int) (lo / 48000.0 * size); k < (int) (lo * std::pow (2.0, 1.0 / 6.0) / 48000.0 * size); ++k)
                    e += acc[(size_t) k];
                out.push_back ((float) (10.0 * std::log10 (e + 1.0e-12)));
            }
            return out;
        };
        const auto distance = [] (const std::vector<float>& x, const std::vector<float>& y)
        {
            double mx = *std::max_element (x.begin(), x.end()), my = *std::max_element (y.begin(), y.end()), d = 0.0;
            for (size_t i = 0; i < x.size(); ++i)
                d += std::abs (std::max (x[i] - mx, -60.0) - std::max (y[i] - my, -60.0));
            return d / (double) x.size();
        };
        const int up = 8192 + 8191 / 4;     // +12 of the 48 semitones of an MPE channel
        const auto bent = play ([&] (juce::MidiBuffer& m) { m.addEvent (juce::MidiMessage::pitchWheel (2, up), 0); }, 60, 64, 2, 3);
        const auto plainUp = play ([] (juce::MidiBuffer&) {}, 72, 64, 1, 1);
        const auto plain = play ([] (juce::MidiBuffer&) {}, 60, 64, 1, 1);
        const double toUp = distance (bands (bent), bands (plainUp)), toPlain = distance (bands (bent), bands (plain));
        const bool pitchOk = toUp < toPlain * 0.6;

        const auto rms = [] (const juce::AudioBuffer<float>& a) { return a.getRMSLevel (0, 48000, a.getNumSamples() - 48000); };
        const auto pressed = play ([] (juce::MidiBuffer& m) { m.addEvent (juce::MidiMessage::channelPressureChange (2, 127), 0); }, 60, 64, 2, 3);
        const auto unpressed = play ([] (juce::MidiBuffer&) {}, 60, 64, 2, 3);
        const float louder = juce::Decibels::gainToDecibels (rms (pressed) / std::max (1.0e-9f, rms (unpressed)));

        const auto centroid = [&] (const juce::AudioBuffer<float>& a)
        {
            const auto v = bands (a);
            double num = 0.0, den = 0.0;
            for (size_t i = 0; i < v.size(); ++i)
            {
                const double w = std::pow (10.0, v[i] / 10.0);
                num += w * (double) i;
                den += w;
            }
            return num / std::max (1.0e-12, den);
        };
        const auto bright = play ([] (juce::MidiBuffer& m) { m.addEvent (juce::MidiMessage::controllerEvent (2, 74, 127), 0);
                                                             m.addEvent (juce::MidiMessage::controllerEvent (3, 74, 127), 0); }, 60, 64, 2, 3);
        const auto dark = play ([] (juce::MidiBuffer& m) { m.addEvent (juce::MidiMessage::controllerEvent (2, 74, 0), 0);
                                                           m.addEvent (juce::MidiMessage::controllerEvent (3, 74, 0), 0); }, 60, 64, 2, 3);
        const double brighter = centroid (bright) - centroid (dark);

        const bool good = pitchOk && louder > 0.5f && brighter > 0.3;
        allGood = allGood && good;
        report << juce::String::charToString ((juce::juce_wchar) ('A' + engine)) << ": bend " << juce::String (toUp, 1) << "/"
               << juce::String (toPlain, 1) << " dB, presión +" << juce::String (louder, 1) << " dB, timbre +" << juce::String (brighter, 2)
               << " bandas" << (good ? "" : " (MAL)") << "; ";
    }
    check (allGood, "MPE en los seis motores: bend, presión y timbre por nota", report);
}

// The audit of 2026-11-14: Reverse does not outlive a sample or a preset, low end in mono, the master
// ceiling, and the favourites.
void setValue (ReanimaProcessor& p, const char* id, float value)
{
    auto* param = p.apvts.getParameter (id);
    param->beginChangeGesture();
    param->setValueNotifyingHost (param->convertTo0to1 (value));
    param->endChangeGesture();
}

juce::AudioBuffer<float> playNote (ReanimaProcessor& p, int note, double seconds, float velocity = 0.8f)
{
    const int block = 512, blocks = (int) (seconds * 48000 / block);
    juce::AudioBuffer<float> all (2, blocks * block), b (2, block);
    for (int k = 0; k < blocks; ++k)
    {
        juce::MidiBuffer midi;
        if (k == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, note, velocity), 0);
        if (k == blocks * 2 / 3)
            midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        b.clear();
        p.processBlock (b, midi);
        for (int c = 0; c < 2; ++c)
            all.copyFrom (c, k * block, b, c, 0, block);
    }
    return all;
}

int factoryIndex (const char* name)
{
    for (int i = 0; i < (int) Factory::presets().size(); ++i)
        if (juce::String::fromUTF8 (Factory::presets()[(size_t) i].name) == juce::String::fromUTF8 (name))
            return i;
    return 0;
}

// A sample loaded by the user (Cargar, or dropped) starts a clean session: engine A, no reverse, no texture,
// no filter, modulation or effects, the sample's own envelope; Volumen, Pan, Snap a C, the playing settings
// and Fijar ADSR stay. A project reopened keeps everything it had.
void checkFreshSample (const juce::File& sampleFile, const juce::File& folder)
{
    const auto other = folder.getChildFile ("Otro sample.wav");
    {
        constexpr double sr = 44100.0;
        juce::AudioBuffer<float> b (2, (int) (1.5 * sr));
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const float v = (float) (0.5 * std::exp (-3.0 * t) * std::sin (2.0 * juce::MathConstants<double>::pi * 330.0 * t));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        other.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (other);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    waitFor ([&] { return p.getSample() != nullptr && ! p.isLoading(); });
    p.serviceMessageThread();
    setValue (p, "engine", 1.0f);
    setValue (p, "grainMix", 0.5f);
    setValue (p, "fltOn", 1.0f);
    setValue (p, "transpose", 5.0f);
    setValue (p, "unison", 3.0f);
    setValue (p, "m1Src", 1.0f);
    setValue (p, "m1Dst", 1.0f);
    setValue (p, "m1Amt", 0.3f);
    setValue (p, "bits", 8.0f);
    setValue (p, "volume", -10.0f);
    setValue (p, "stereoWidth", 30.0f);
    setValue (p, "polyMode", 1.0f);
    setValue (p, "glide", 120.0f);
    p.setFxSlotType (0, Fx::Reverb);
    p.setSnapPreference (true);
    p.apvts.state.setProperty ("presetName", "Algo", nullptr);
    waitFor ([&] { return ! p.isLoading(); });
    wait (200);
    p.serviceMessageThread();

    // What a project holds comes back as it was (a project never starts a fresh session).
    juce::MemoryBlock state;
    p.getStateInformation (state);

    p.loadSample (other);
    waitFor ([&] { return p.getSample() != nullptr && ! p.isLoading() && p.getSample()->name == "Otro sample"; });
    wait (300);
    p.serviceMessageThread();
    const auto& d = p.getSample()->detected;
    const bool clean = p.paramValue (P::Engine) < 0.5f && p.paramValue (P::GrainMix) == 0.0f && p.paramValue (P::FltOn) < 0.5f
                    && p.paramValue (P::Transpose) == 0.0f && p.paramValue (P::Unison) == 1.0f && p.paramValue (P::M1Src) < 0.5f
                    && p.paramValue (P::Bits) == 24.0f && p.paramValue (P::fxType (0)) < 0.5f && p.paramValue (P::Reverse) < 0.5f;
    const bool envelope = std::abs (p.paramValue (P::AmpA) - d.attack * 1000.0f) < 0.5f && std::abs (p.paramValue (P::AmpR) - d.release * 1000.0f) < 1.0f
                       && std::abs (p.paramValue (P::AmpS) - d.sustain) < 1.0e-3f;
    const bool kept = std::abs (p.paramValue (P::Volume) + 10.0f) < 0.01f && std::abs (p.paramValue (P::Width) - 30.0f) < 0.01f
                   && p.paramValue (P::SnapC) > 0.5f && p.snapPinned() && p.paramValue (P::PolyMode) > 0.5f && std::abs (p.paramValue (P::Glide) - 120.0f) < 0.5f;
    const bool unnamed = p.getPresetName().isEmpty();
    check (clean && envelope && kept && unnamed, "un sample nuevo empieza limpio: motor A, sin efectos, filtro, modulación ni transformaciones, con su ADSR",
           juce::String (clean ? "limpio " : "HEREDA ") + (envelope ? "ADSR propio " : "ADSR AJENO ") + (kept ? "conserva salida/Snap/interpretación " : "PIERDE PREFERENCIAS ")
               + (unnamed ? "sin preset" : "PRESET ANTIGUO"));

    // Undo brings back the sample before and everything it had.
    p.undo();
    waitFor ([&] { return ! p.isLoading() && p.getSample() != nullptr && p.getSample()->name != "Otro sample"; });
    wait (300);
    p.serviceMessageThread();
    const bool undone = p.paramValue (P::Engine) > 0.5f && p.paramValue (P::fxType (0)) > 0.5f && std::abs (p.paramValue (P::Transpose) - 5.0f) < 0.01f;
    check (undone, "Deshacer tras cargar un sample recupera el anterior con todos sus ajustes",
           "motor " + juce::String (p.paramValue (P::Engine), 0) + ", ranura 1 " + juce::String (p.paramValue (P::fxType (0)), 0));

    // A project opened is never reset.
    ReanimaProcessor reopened;
    reopened.prepareToPlay (48000.0, 512);
    reopened.setStateInformation (state.getData(), (int) state.getSize());
    waitFor ([&] { return reopened.getSample() != nullptr && ! reopened.isLoading(); });
    wait (300);
    reopened.serviceMessageThread();
    check (reopened.paramValue (P::Engine) > 0.5f && reopened.paramValue (P::fxType (0)) > 0.5f && std::abs (reopened.paramValue (P::Transpose) - 5.0f) < 0.01f,
           "un proyecto reabierto conserva su motor, efectos y ajustes");

    // Fijar ADSR closed: the envelope stays as it was set.
    setValue (p, "envLock", 1.0f);
    setValue (p, "ampA", 777.0f);
    p.loadSample (other);
    waitFor ([&] { return p.getSample() != nullptr && ! p.isLoading() && p.getSample()->name == "Otro sample"; });
    wait (300);
    p.serviceMessageThread();
    check (std::abs (p.paramValue (P::AmpA) - 777.0f) < 1.0f && p.paramValue (P::EnvLock) > 0.5f, "con Fijar ADSR cerrado, el sample nuevo conserva tu envolvente",
           juce::String (p.paramValue (P::AmpA), 0) + " ms");
    p.setSnapPreference (false);
    other.deleteFile();
}

// Deleting one of the user's presets: only files of the preset folder; out of the favourites; the sound loaded
// stays; the list offers deleting for the user's own and never for the factory ones.
void checkDeletePreset (const juce::File& sampleFile, const juce::File& folder)
{
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    waitFor ([&] { return p.getSample() != nullptr && ! p.isLoading(); });
    folder.deleteRecursively();
    p.setPresetFolder (folder);
    setValue (p, "sampleGain", 4.0f);
    const juce::String name = "Prueba borrar " + juce::String (juce::Random::getSystemRandom().nextInt (100000));
    p.savePreset (name);
    p.savePreset (name + " b");
    const auto file = folder.getChildFile (name + ReanimaProcessor::presetExtension);
    PresetBar::setFavourite (name, true);

    bool userDeletable = false, factoryFixed = true;
    {
        PresetBar bar (p);
        auto menu = bar.buildMenu ({}, p.getPresets());
        std::function<void (const juce::PopupMenu&)> visit = [&] (const juce::PopupMenu& m)
        {
            for (juce::PopupMenu::MenuItemIterator it (m); it.next();)
            {
                const auto& x = it.getItem();
                if (x.subMenu != nullptr)
                    visit (*x.subMenu);
                if (auto* item = dynamic_cast<PresetItem*> (x.customComponent.get()))
                {
                    if (x.itemID >= 2000 && x.itemID < 5000)
                        factoryFixed = factoryFixed && ! item->canDelete();
                    else if (x.itemID >= 1 && x.itemID < 1000)
                        userDeletable = item->canDelete() || userDeletable;
                }
            }
        };
        visit (menu);
    }

    const bool removed = PresetBar::removePreset (p, file);
    const bool gone = ! file.existsAsFile() && p.getPresets().size() == 1 && ! PresetBar::favourites().contains (name);
    const bool soundKept = std::abs (p.paramValue (P::SampleGain) - 4.0f) < 0.01f && p.getSample() != nullptr;
    const auto outside = folder.getParentDirectory().getChildFile (juce::String ("fuera") + ReanimaProcessor::presetExtension);
    outside.replaceWithText ("<x/>");
    const bool guarded = ! p.deletePreset (outside) && outside.existsAsFile() && ! p.deletePreset (file);
    outside.deleteFile();
    check (removed && gone && soundKept && guarded && userDeletable && factoryFixed,
           "borrar un preset tuyo: sale de la lista y de favoritos, el sonido cargado se queda; los de fábrica no se pueden borrar",
           juce::String (removed && gone ? "borrado " : "NO BORRA ") + (soundKept ? "sonido intacto " : "CAMBIA EL SONIDO ")
               + (guarded ? "sólo su carpeta " : "BORRA FUERA ") + (userDeletable ? "papelera en los tuyos " : "SIN PAPELERA ")
               + (factoryFixed ? "fábrica protegida" : "FÁBRICA BORRABLE"));
    setValue (p, "sampleGain", 0.0f);
    folder.deleteRecursively();
}

// Dropping on the window: every format the computer reads (whatever the case of the extension), a drag that
// arrives as a file:// URL, and nothing that is not audio.
void checkDrop (const juce::File& sampleFile, const juce::File& folder)
{
    folder.createDirectory();
    const auto upper = folder.getChildFile ("Arrastrado DESDE ableton.WAV");
    sampleFile.copyFileTo (upper);
    const auto text = folder.getChildFile ("nota.txt");
    text.replaceWithText ("no es audio");

    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    waitFor ([&] { return p.getSample() != nullptr && ! p.isLoading(); });
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto* ed = dynamic_cast<ReanimaEditor*> (e.get());
    const bool wants = ed->isInterestedInFileDrag ({ text.getFullPathName(), upper.getFullPathName() })
                    && ! ed->isInterestedInFileDrag ({ text.getFullPathName() });
    ed->filesDropped ({ text.getFullPathName(), upper.getFullPathName() }, 10, 10);
    const bool loaded = waitFor ([&] { return ! p.isLoading() && p.getSample() != nullptr && p.getSample()->name == "Arrastrado DESDE ableton"; });
    const auto url = juce::URL (upper).toString (false);
    const bool textWanted = ed->isInterestedInTextDrag (url) && ! ed->isInterestedInTextDrag ("hola");
    const auto wildcard = SampleAnalysis::audioWildcard();
    const bool formats = wildcard.contains ("*.wav") && wildcard.contains ("*.aif") && wildcard.contains ("*.flac") && wildcard.contains ("*.mp3") && wildcard.contains ("*.ogg");
    check (wants && loaded && textWanted && formats, "arrastrar: carga el primer audio entre los archivos, con extensión en mayúsculas o como URL de texto",
           juce::String (wants ? "acepta " : "NO ACEPTA ") + (loaded ? "carga " : "NO CARGA ") + (textWanted ? "URL ok " : "URL NO ") + wildcard);
    e.reset();
    folder.deleteRecursively();
}

// A loop loaded by the user plays as LOOP by itself (its name and length say so), with its gate; MOTOR shows
// the loop's controls; back to ONE SHOT the sample's own envelope returns; a one shot stays a one shot.
void checkLoopMode (const juce::File& folder)
{
    folder.createDirectory();
    const auto loopFile = folder.getChildFile ("Prueba drums loop 100bpm.wav");
    {
        constexpr double sr = 48000.0, bpm = 100.0;
        const int n = (int) std::lround (4 * 60.0 / bpm * sr);
        juce::AudioBuffer<float> b (2, n);
        juce::Random rng (5);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr, beat = std::fmod (t, 60.0 / bpm), half = std::fmod (t + 30.0 / bpm, 60.0 / bpm);
            const float v = (float) (0.6 * std::exp (-beat / 0.08) * std::sin (2.0 * juce::MathConstants<double>::pi * 60.0 * beat)
                                     + 0.25 * std::exp (-half / 0.02) * (rng.nextFloat() * 2.0 - 1.0));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        loopFile.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (loopFile);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (folder.getParentDirectory().getChildFile ("Pluck A3.wav"));
    waitFor ([&] { return p.getSample() != nullptr && ! p.isLoading(); });
    const bool pluckOneShot = (int) p.paramValue (P::PlayMode) == P::PlayOneShot;
    p.loadSample (loopFile);
    waitFor ([&] { return ! p.isLoading() && p.getSample() != nullptr && p.getSample()->name == "Prueba drums loop 100bpm"; });
    wait (300);
    p.serviceMessageThread();
    const auto& info = p.getSample()->loopInfo;
    const bool loop = (int) p.paramValue (P::PlayMode) == P::PlayLoop && std::abs (p.paramValue (P::AmpA) - 1.0f) < 0.01f
                   && std::abs (p.paramValue (P::AmpR) - 30.0f) < 0.5f && info.beats == 4;

    bool panel = false, sliceShown = false;
    {
        std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
        e->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
        e->setVisible (true);
        wait (400);
        juce::Component* beatsChoice = nullptr;
        juce::Component* warpChoice = nullptr;
        std::function<juce::Component* (juce::Component&, const juce::String&)> find = [&] (juce::Component& c, const juce::String& id) -> juce::Component*
        {
            if (c.getComponentID() == id)
                return &c;
            for (auto* child : c.getChildren())
                if (auto* f = find (*child, id))
                    return f;
            return nullptr;
        };
        beatsChoice = find (*e, "p:" + juce::String (P::LoopBeats));
        warpChoice = find (*e, "p:" + juce::String (P::WarpMode));
        panel = beatsChoice != nullptr && beatsChoice->isVisible() && (warpChoice == nullptr || ! warpChoice->isVisible());
        const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
        auto shotFile = folder.getParentDirectory().getChildFile ("11_loop.png");
        shotFile.deleteFile();
        juce::FileOutputStream os (shotFile);
        juce::PNGImageFormat().writeImageToStream (img, os);
        // SLICE: its own controls, the markers with their keys on the waveform.
        setValue (p, "loopKind", 1.0f);
        setValue (p, "ampR", 8000.0f);      // a preset's long release: the loop must still fill the width
        wait (400);
        {
            auto order = p.getSliceOrder();
            if (order.size() >= 3)
                std::swap (order[0], order[2]);
            p.setSliceOrder (order);
        }
        p.serviceMessageThread();
        wait (200);
        auto* sliceBy = find (*e, "p:" + juce::String (P::SliceBy));
        auto* algoChoice = find (*e, "p:" + juce::String (P::LoopAlgo));
        sliceShown = sliceBy != nullptr && sliceBy->isVisible() && (algoChoice == nullptr || ! algoChoice->isVisible()) && p.getSlices().size() >= 2;
        const auto img2 = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
        auto shot2 = folder.getParentDirectory().getChildFile ("11b_slice.png");
        shot2.deleteFile();
        juce::FileOutputStream os2 (shot2);
        juce::PNGImageFormat().writeImageToStream (img2, os2);
        // Three keys held: three slices lit, a playhead in each, from the engine.
        {
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer keys;
            for (const int k : { 60, 63, 66 })
                keys.addEvent (juce::MidiMessage::noteOn (1, k, 0.9f), 0);
            buf.clear();
            p.processBlock (buf, keys);
            for (int i = 0; i < 12; ++i)
            {
                juce::MidiBuffer none;
                buf.clear();
                p.processBlock (buf, none);
            }
            wait (250);
            const auto img3 = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
            auto shot3 = folder.getParentDirectory().getChildFile ("11c_slice_tocando.png");
            shot3.deleteFile();
            juce::FileOutputStream os3 (shot3);
            juce::PNGImageFormat().writeImageToStream (img3, os3);
            // EDICIÓN with the slices' order changed: the strip and the exports.
            std::function<juce::TabbedComponent* (juce::Component&)> tabsOf = [&] (juce::Component& c) -> juce::TabbedComponent*
            {
                if (auto* t = dynamic_cast<juce::TabbedComponent*> (&c))
                    return t;
                for (auto* child : c.getChildren())
                    if (auto* t = tabsOf (*child))
                        return t;
                return nullptr;
            };
            if (auto* tabs = tabsOf (*e))
            {
                showTab (tabs, 1);
                wait (300);
                const auto img4 = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
                auto shot4 = folder.getParentDirectory().getChildFile ("11d_edicion_slices.png");
                shot4.deleteFile();
                juce::FileOutputStream os4 (shot4);
                juce::PNGImageFormat().writeImageToStream (img4, os4);
                showTab (tabs, 0);
                wait (100);
            }
        }
        setValue (p, "loopKind", 0.0f);
        wait (200);
    }

    // Back to ONE SHOT by hand: the sample's own envelope.
    setValue (p, "playMode", 0.0f);
    wait (200);
    p.serviceMessageThread();
    const auto& d = p.getSample()->detected;
    const bool back = std::abs (p.paramValue (P::AmpA) - d.attack * 1000.0f) < 0.5f && std::abs (p.paramValue (P::AmpR) - d.release * 1000.0f) < 1.0f;

    // A preset keeps the sample's mode; the project keeps everything.
    setValue (p, "playMode", 1.0f);
    wait (200);
    p.serviceMessageThread();
    p.applyFactoryPreset (5);
    const bool presetKeeps = (int) p.paramValue (P::PlayMode) == P::PlayLoop;
    juce::MemoryBlock state;
    p.getStateInformation (state);
    ReanimaProcessor reopened;
    reopened.prepareToPlay (48000.0, 512);
    reopened.setStateInformation (state.getData(), (int) state.getSize());
    waitFor ([&] { return reopened.getSample() != nullptr && ! reopened.isLoading(); });
    wait (200);
    reopened.serviceMessageThread();
    const bool projectKeeps = (int) reopened.paramValue (P::PlayMode) == P::PlayLoop;

    check (pluckOneShot && loop && panel && sliceShown && back && presetKeeps && projectKeeps,
           "un loop cargado pasa solo a LOOP (4 tiempos, puerta 1/30 ms) y MOTOR muestra sus controles; ONE SHOT recupera su ADSR; preset y proyecto lo conservan",
           juce::String (pluckOneShot ? "pluck one shot " : "PLUCK LOOP ") + (loop ? "loop " : "NO LOOP ") + (panel ? "panel " : "PANEL MAL ") + (sliceShown ? "slice " : "SLICE MAL ")
               + (back ? "adsr vuelve " : "ADSR NO VUELVE ") + (presetKeeps ? "preset ok " : "PRESET LO QUITA ") + (projectKeeps ? "proyecto ok" : "PROYECTO LO PIERDE"));
    folder.deleteRecursively();
}

void checkAudit (const juce::File& sampleFile)
{
    {
        // A bowed note: there in 120 ms at -4.4 dB, then swelling to the top over two seconds. Its attack ends
        // where it settles, not at the top; a project saved by 0.9.5 with the envelope it detected then (attack
        // at the top) opens with the new detection, and still plays the file as it is.
        constexpr double sr = 48000.0;
        juce::AudioBuffer<float> b (2, (int) (3.5 * sr));
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr;
            const double env = t < 0.12 ? 0.6 * t / 0.12 : t < 2.3 ? 0.6 + 0.4 * (t - 0.12) / 2.18 : t < 3.2 ? 1.0 : (3.5 - t) / 0.3;
            double v = 0.0;
            for (int h = 1; h <= 6; ++h)
                v += std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * h * t) / h;
            b.setSample (0, i, (float) (0.4 * env * v));
            b.setSample (1, i, (float) (0.4 * env * v));
        }
        auto file = sampleFile.getParentDirectory().getChildFile ("Arco A3.wav");
        file.deleteFile();
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        ReanimaProcessor a;
        a.prepareToPlay (48000.0, 512);
        a.loadSampleNow (file);
        waitFor ([&] { return a.getSample() != nullptr && ! a.isLoading(); });
        const auto data = a.getSample();
        const auto now = data->detected, before = data->earlierDetected;
        check (data->hasEarlierDetected && now.attack < 0.3f && before.attack > 1.5f, "el ataque de una nota que sigue creciendo acaba donde se asienta",
               "ahora " + juce::String (now.attack * 1000.0f, 0) + " ms, antes " + juce::String (before.attack * 1000.0f, 0) + " ms");

        // Saved by 0.9.5: the envelope as it detected it.
        for (const auto& [id, v] : { std::pair { "ampA", before.attack * 1000.0f }, { "ampCurve", before.curve }, { "ampD", before.decay * 1000.0f },
                                    { "ampS", before.sustain }, { "ampFade", before.fadeDbPerSec }, { "ampR", before.release * 1000.0f } })
            setValue (a, id, v);
        juce::MemoryBlock state;
        a.getStateInformation (state);
        const auto reopen = [&] (int version)
        {
            auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
            xml->setAttribute ("stateVersion", version);
            juce::MemoryBlock old;
            juce::AudioProcessor::copyXmlToBinary (*xml, old);
            auto q = std::make_unique<ReanimaProcessor>();
            q->prepareToPlay (48000.0, 512);
            q->setStateInformation (old.getData(), (int) old.getSize());
            waitFor ([&] { return q->getSample() != nullptr && ! q->isLoading(); });
            wait (100);
            q->serviceMessageThread();
            return q;
        };
        const auto old = reopen (4), recent = reopen (5);
        const auto& od = old->getSample()->detected;
        const bool converted = std::abs (old->paramValue (P::AmpA) - od.attack * 1000.0f) < 1.0f && std::abs (old->paramValue (P::AmpS) - od.sustain) < 1.0e-3f
                               && std::abs (old->paramValue (P::AmpD) - od.decay * 1000.0f) < 1.0f && std::abs (od.attack - now.attack) < 1.0e-4f;
        const bool kept = std::abs (recent->paramValue (P::AmpA) - before.attack * 1000.0f) < 1.0f;
        check (converted && kept, "un proyecto de 0.9.5 con la envolvente detectada abre con la detección nueva (suena el archivo tal cual)",
               "antiguo: ataque " + juce::String (old->paramValue (P::AmpA), 0) + " ms; actual con valores propios: "
                   + juce::String (recent->paramValue (P::AmpA), 0) + " ms");
        file.deleteFile();
    }
    {
        ReanimaProcessor p;
        p.prepareToPlay (48000.0, 512);
        p.loadSampleNow (sampleFile);
        waitFor ([&] { return ! p.isLoading(); });
        const auto settle = [&] { wait (200); p.serviceMessageThread(); waitFor ([&] { return ! p.isLoading(); }); wait (200); p.serviceMessageThread(); };
        setValue (p, "reverse", 1.0f);
        settle();
        const bool on = p.getSample()->reversed;
        p.applyFactoryPreset (0);
        settle();
        const bool presetClears = p.paramValue (P::Reverse) < 0.5f && ! p.getSample()->reversed;
        const bool undid = p.undo();
        std::printf ("   reverse: deshacer %d, param justo después %.0f\n",(int) undid, p.paramValue (P::Reverse));
        settle();
        const bool undoBack = p.paramValue (P::Reverse) > 0.5f;
        std::printf ("   reverse: tras deshacer param %.0f sample %d preset '%s'\n", p.paramValue (P::Reverse), (int) p.getSample()->reversed, p.getPresetName().toRawUTF8());
        p.loadSampleNow (sampleFile);
        settle();
        const bool sampleClears = p.paramValue (P::Reverse) < 0.5f && ! p.getSample()->reversed;
        p.applyFactoryPreset (factoryIndex ("Al revés"));
        settle();
        const bool presetSets = p.paramValue (P::Reverse) > 0.5f && p.getSample()->reversed;
        std::printf ("   reverse: al revés param %.0f sample %d, cargando %d\n", p.paramValue (P::Reverse), (int) p.getSample()->reversed, (int) p.isLoading());
        check (on && presetClears && undoBack && sampleClears && presetSets,
               "Reverse: no pasa a otro preset ni a otro sample; un preset que lo pide lo pone; deshacer lo devuelve",
               juce::String (on ? "on " : "OFF? ") + (presetClears ? "preset limpia " : "PRESET NO LIMPIA ") + (undoBack ? "deshacer ok " : "DESHACER NO ")
                   + (sampleClears ? "sample limpia " : "SAMPLE NO LIMPIA ") + (presetSets ? "preset al revés ok" : "PRESET AL REVÉS NO"));
    }
    {
        // Low end of the side signal (L-R) with Graves mono at 0 and at 150 Hz, on a wide preset.
        const auto sideLow = [&] (float hz)
        {
            ReanimaProcessor p;
            p.prepareToPlay (48000.0, 512);
            p.loadSampleNow (sampleFile);
            waitFor ([&] { return ! p.isLoading(); });
            p.applyFactoryPreset (factoryIndex ("Puerta trance"));
            wait (200);
            p.serviceMessageThread();
            waitFor ([&] { return ! p.isLoading(); });
            setValue (p, "monoBass", hz);
            wait (100);
            p.serviceMessageThread();
            const auto a = playNote (p, 36, 2.0);
            double lo = 0.0, all = 0.0, z1 = 0.0, z2 = 0.0;
            const double k = 1.0 - std::exp (-2.0 * 3.14159265 * 60.0 / 48000.0);
            for (int i = 0; i < a.getNumSamples(); ++i)
            {
                const double s = 0.5 * (a.getSample (0, i) - a.getSample (1, i));
                z1 += k * (s - z1);
                z2 += k * (z1 - z2);
                lo += z2 * z2;
                all += (double) a.getSample (0, i) * a.getSample (0, i);
            }
            return 10.0 * std::log10 (std::max (1.0e-20, lo) / std::max (1.0e-12, all));
        };
        const double open = sideLow (0.0f), mono = sideLow (150.0f);
        check (mono < open - 12.0, "Graves mono: el lado (L-R) bajo 60 Hz baja con el control",
               juce::String (open, 1) + " dB -> " + juce::String (mono, 1) + " dB");
    }
    {
        // Volume at +12 dB with the filter drive up: the output never passes -0.6 dBFS. At the default
        // level a normal note stays under the -3 dBFS knee, untouched.
        ReanimaProcessor p;
        p.prepareToPlay (48000.0, 512);
        p.loadSampleNow (sampleFile);
        waitFor ([&] { return ! p.isLoading(); });
        const float def = p.paramValue (P::Volume);
        const auto quiet = playNote (p, 60, 1.5);
        setValue (p, "volume", 12.0f);
        setValue (p, "fltDrive", 24.0f);
        wait (100);
        p.serviceMessageThread();
        const auto loud = playNote (p, 48, 1.5, 1.0f);
        const float peakQuiet = quiet.getMagnitude (0, quiet.getNumSamples()), peakLoud = loud.getMagnitude (0, loud.getNumSamples());
        check (std::abs (def + 6.0f) < 0.01f && peakLoud <= 0.9334f && peakLoud > 0.5f && peakQuiet < 0.7079f,
               "Master: -6 dB por defecto; nota normal sin tocar; a +12 dB la salida no pasa de -0,6 dBFS",
               "defecto " + juce::String (def, 1) + " dB; pico normal " + juce::String (juce::Decibels::gainToDecibels (peakQuiet), 1)
                   + " dBFS; pico a +12 dB " + juce::String (juce::Decibels::gainToDecibels (peakLoud), 2) + " dBFS");
    }
    {
        // Favourites on this computer's settings; what was there is put back.
        auto& s = PresetBar::settingsFile();
        const juce::String name = "Prueba favorito " + juce::String (juce::Random::getSystemRandom().nextInt (100000)), other = name + " b";
        std::vector<std::pair<juce::String, juce::String>> saved;
        for (const char* key : { PresetUsage::key, "autoFavourites" })
            saved.push_back ({ key, s.getValue (key) });
        // The heart beside each preset in the list: a click on it marks it and a second one unmarks it; a click
        // on the name loads the preset and leaves the favourites alone.
        bool heartOn = false, heartOff = false, nameLeaves = false;
        {
            PresetItem item (name, "Prueba", false);
            item.setSize (260, 24);
            const auto click = [&item] (juce::Point<float> at)
            {
                const auto now = juce::Time::getCurrentTime();
                item.mouseUp (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                &item, &item, now, at, now, 1, false));
            };
            const auto heart = item.heartArea().getCentre().toFloat();
            click (heart);
            heartOn = PresetBar::favourites().contains (name);
            click ({ 40.0f, 12.0f });
            nameLeaves = PresetBar::favourites().contains (name);
            click (heart);
            heartOff = ! PresetBar::favourites().contains (name);
        }
        // FAVS is the first category of the list, a submenu like the others, holding only the marked presets.
        bool favsFirst = false, onlyFavs = false, sameLevel = false;
        {
            ReanimaProcessor q;
            PresetBar bar (q);
            auto menu = bar.buildMenu ({ name, ReanimaProcessor::factoryPresetName (3) }, {});
            std::vector<const juce::PopupMenu::Item*> top;
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                if (! it.getItem().isSectionHeader && ! it.getItem().isSeparator)
                    top.push_back (&it.getItem());
            if (top.size() > 2 && top[0]->subMenu != nullptr)
            {
                favsFirst = top[0]->text.contains ("FAVS");
                int marked = 0, others = 0;
                for (juce::PopupMenu::MenuItemIterator in (*top[0]->subMenu); in.next();)
                {
                    const auto& x = in.getItem();
                    if (x.isSeparator)
                        continue;
                    if (x.itemID >= 5000 && x.itemID <= 5001 && dynamic_cast<PresetItem*> (x.customComponent.get()) != nullptr)
                        ++marked;
                    else if (x.itemID != 4999)
                        ++others;
                }
                onlyFavs = marked == 2 && others == 0;
                // (13-12-2026) the twelve categories and the Archivo beside FAVS; Fiel al sample a line of its own
                int subMenus = 0;
                for (const auto* t : top)
                    subMenus += t->subMenu != nullptr ? 1 : 0;
                sameLevel = subMenus >= 15 && top[1]->text.contains ("Fiel al sample");
            }
        }
        check (favsFirst && onlyFavs && sameLevel, "FAVS es la primera categoría del navegador y sólo muestra los presets con corazón",
               juce::String (favsFirst ? "primera " : "NO ES LA PRIMERA ") + (onlyFavs ? "sólo favoritos " : "CONTENIDO MAL ")
                   + (sameLevel ? "mismo nivel" : "OTRO NIVEL"));

        PresetUsage (s).forget (name);
        PresetBar::setFavourite (name, true);
        const bool added = PresetBar::favourites().contains (name);
        PresetBar::setFavourite (name, false);
        const bool removed = ! PresetBar::favourites().contains (name);
        for (int k = 0; k < 6; ++k)
            PresetBar::countUse (name);
        const bool dismissedStays = ! PresetBar::favourites().contains (name);
        PresetUsage (s).forget (name);
        for (int k = 0; k < 4; ++k)
            PresetBar::countUse (name);
        const bool fourNo = ! PresetBar::favourites().contains (name);
        PresetBar::countUse (name);
        const bool fiveYes = PresetBar::favourites().contains (name);
        s.setValue ("autoFavourites", false);
        for (int k = 0; k < 6; ++k)
            PresetBar::countUse (other);
        const bool offNo = ! PresetBar::favourites().contains (other);
        for (const auto& [key, value] : saved)
            if (value.isEmpty())
                s.removeValue (key);
            else
                s.setValue (key, value);
        s.saveIfNeeded();
        check (heartOn && nameLeaves && heartOff, "Favoritos: el corazón de cada preset de la lista lo marca y lo desmarca",
               juce::String (heartOn ? "marca " : "NO MARCA ") + (nameLeaves ? "el nombre no lo toca " : "EL NOMBRE LO QUITA ")
                   + (heartOff ? "desmarca" : "NO DESMARCA"));
        check (added && removed && dismissedStays && fourNo && fiveYes && offNo, "Favoritos: corazón, quitar a mano, automático a los 5 usos y desactivable",
               juce::String (added ? "añade " : "NO AÑADE ") + (removed ? "quita " : "NO QUITA ") + (dismissedStays ? "respeta quitado " : "VUELVE SOLO ")
                   + (fourNo && fiveYes ? "5 usos ok " : "USOS MAL ") + (offNo ? "apagado ok" : "APAGADO NO"));
    }
}

void checkLoading (const juce::File& sampleFile)
{
    // Closing the plugin in the middle of an analysis.
    for (int i = 0; i < 5; ++i)
    {
        ReanimaProcessor p;
        p.prepareToPlay (44100.0, 512);
        p.loadSample (sampleFile);
        p.loadSample (sampleFile);
    }
    check (true, "cerrar el plugin durante un análisis no falla");

    // Leaving engine A completes the analysis in the background, keeping the knobs.
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSample (sampleFile);
    check (p.isLoading(), "la carga no bloquea", "");
    check (waitFor ([&] { return ! p.isLoading() && p.getSample() != nullptr; }), "la carga en segundo plano termina");
    check (! p.getSample()->forAllEngines, "el motor A carga sólo lo que necesita");

    auto* decay = p.apvts.getParameter ("ampD");
    decay->setValueNotifyingHost (0.7f);
    p.apvts.getParameter ("engine")->setValueNotifyingHost (0.2f);     // B · Reenvolvente
    check (waitFor ([&] { return p.getSample()->forAllEngines && ! p.isLoading(); }), "cambiar de motor completa el análisis");
    check (std::abs (decay->getValue() - 0.7f) < 1.0e-5f, "completar el análisis respeta los mandos");

    // The padlock keeps the envelope through a new sample; open, the sample's own values come in.
    p.apvts.getParameter ("envLock")->setValueNotifyingHost (1.0f);
    decay->setValueNotifyingHost (0.42f);
    p.loadSample (sampleFile);
    waitFor ([&] { return ! p.isLoading(); });
    check (std::abs (decay->getValue() - 0.42f) < 1.0e-5f, "con el candado cerrado, un sample nuevo no cambia el ADSR");
    p.apvts.getParameter ("envLock")->setValueNotifyingHost (0.0f);
    p.loadSample (sampleFile);
    waitFor ([&] { return ! p.isLoading(); });
    check (std::abs (p.paramValue (P::AmpD) - p.getSample()->detected.decay * 1000.0f) < 1.0f, "con el candado abierto, toma el decay detectado");

    p.apvts.getParameter ("reverse")->setValueNotifyingHost (1.0f);
    check (waitFor ([&] { return p.getSample()->reversed && ! p.isLoading(); }), "Reverse reanaliza en segundo plano");

    const auto broken = sampleFile.getSiblingFile ("roto.wav");
    broken.replaceWithText ("esto no es audio");
    p.loadSample (broken);
    waitFor ([&] { return ! p.isLoading(); });
    check (p.takeLoadError().isNotEmpty(), "un archivo dañado da un aviso");
    broken.deleteFile();
}

// manual (30-11-2026): the pictures of the manuals (docs/manual), twice the size of the window, and where each panel is
// (secciones.json), so the manuals can cut out a panel. ReanimaSnapshot <carpeta> manual [sample]
// «Clip de Live» (28-12-2026): the audio clip selected in Live, told by a MASTER LINK made up here, in a real window.
int checkLiveClip (const juce::File& pluck, const juce::File& out)
{
    ReanimaEditor::offerWelcome = false;
    ReanimaProcessor::masterLinkDefault = true;
    const auto folder = out.getChildFile (juce::String::fromUTF8 ("clip ñ de Live"));
    folder.createDirectory();
    constexpr double rate = 48000.0;
    // a drum pattern at 100 BPM, 6 bars (14.4 s), every beat different
    juce::AudioBuffer<float> song (2, (int) (14.4 * rate));
    juce::Random rng (3);
    song.clear();
    for (int beat = 0; beat < 48; ++beat)
        for (int i = 0; i < 12000; ++i)
        {
            const float v = (float) (std::exp (-i / 2500.0) * (0.35 * std::sin (i * 0.0075 * (1 + beat % 5)) + 0.25 * (rng.nextFloat() - 0.5f)));
            song.addSample (0, beat * 14400 + i, v);
            song.addSample (1, beat * 14400 + i, v * 0.8f);
        }
    const auto file = folder.getChildFile ("Bateria larga.wav");
    file.deleteFile();
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (file), rate, 2, 24, {}, 0));
        w->writeFromAudioSampleBuffer (song, 0, song.getNumSamples());
    }

    auto p = std::make_unique<ReanimaProcessor>();
    p->prepareToPlay (rate, 512);
    const auto ready = [] (ReanimaProcessor& q) { return waitFor ([&q] { q.serviceMessageThread(); return ! q.isLoading() && q.getSample() != nullptr; }, 60000); };
    p->loadSampleNow (pluck);
    ready (*p);
    p->setKeySync (false);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
    editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
    editor->setVisible (true);
    std::function<juce::Component* (juce::Component&, const juce::String&)> find = [&] (juce::Component& c, const juce::String& id) -> juce::Component*
    {
        for (auto* child : c.getChildren())
            if (child->getComponentID() == id) return child;
            else if (auto* f = find (*child, id)) return f;
        return nullptr;
    };
    auto* button = dynamic_cast<juce::TextButton*> (find (*editor, "liveClip"));
    auto* net = p->liveLink();
    if (button == nullptr || net == nullptr || net->port() == 0)
    {
        check (false, "clip: hay botón y puerto");
        return 1;
    }
    if (net->alive())
        std::printf ("  (hay un MASTER LINK de verdad enviando en este ordenador: puede mezclarse)\n");
    const auto picture = [&] (const char* name)
    {
        const auto img = editor->createComponentSnapshot ({ 0, 0, editor->getWidth(), 110 }, true, 2.0f);
        const auto png = out.getChildFile (name);
        png.deleteFile();
        juce::FileOutputStream s (png);
        juce::PNGImageFormat().writeImageToStream (img, s);
    };
    wait (400);
    check (! button->isVisible() && p->masterLink() == nullptr, "clip: sin MASTER LINK no hay botón, y SYNC DAW sigue apagado");
    picture ("clip_sin.png");

    juce::DatagramSocket socket;
    const auto send = [&] (int kind, const juce::String& name, const juce::String& path, int warp, double from, double to, double bpm)
    {
        juce::MemoryOutputStream o;
        const auto text = [&o] (const juce::String& s) { const auto* u = s.toRawUTF8(); const int n = (int) std::strlen (u); o.write (u, (size_t) n); for (int i = n; i < ((n + 4) & ~3); ++i) o.writeByte (0); };
        text ("/ml/clip");
        text (",iiissiffff");
        for (const int v : { 1, 4242, kind }) o.writeIntBigEndian (v);
        text (name);
        text (path.removeCharacters ("\\"));       // as Max sends it on Windows
        o.writeIntBigEndian (warp);
        for (const double v : { from, to, bpm, 0.0 }) o.writeFloatBigEndian ((float) v);
        socket.write ("127.0.0.1", net->port(), o.getData(), (int) o.getDataSize());
        wait (450);
    };
    const auto path = file.getFullPathName();
    const auto press = [&] { button->onClick(); };
    const auto value = [&] (int i) { return p->paramValue (i); };

    send (2, "Acordes", "", 0, 0, 0, 0);
    check (button->isVisible() && ! button->isEnabled() && button->getTooltip().contains ("MIDI"), "clip: con uno MIDI el botón sale apagado y dice por qué", button->getTooltip());
    send (1, "Perdido", folder.getChildFile ("no esta.wav").getFullPathName(), 0, 0, 2, 0);
    check (! button->isEnabled() && button->getTooltip().contains ("No se encuentra"), "clip: sin su archivo, apagado y dice por qué");

    // bars 2 and 3 (2.4 s to 7.2 s), with warp at 100 BPM
    send (1, juce::String::fromUTF8 ("Mi estribillo ñ"), path, 1, 2.4, 7.2, 100.0);
    check (button->isEnabled() && button->getTooltip().contains (juce::String::fromUTF8 ("Mi estribillo ñ")), "clip: uno de audio enciende el botón y dice cuál es");
    picture ("clip_con.png");
    const auto before = p->getSample();
    press();
    check (ready (*p) && p->getSample() != before, "clip: carga");
    wait (100);
    const auto matches = [&] (const SampleData& s, int from, int length)
    {
        float worst = s.length == length && s.loopAudio.getNumSamples() >= length ? 0.0f : 9.0f;       // (audio has its ends faded)
        for (int ch = 0; ch < 2 && worst < 1.0f; ++ch)
            for (int i = 0; i < length; ++i)
                worst = std::max (worst, std::abs (s.loopAudio.getSample (ch, i) - song.getSample (ch, from + i)));
        return worst;
    };
    const float worst = matches (*p->getSample(), 115200, 230400);
    check (worst < 1.0e-6f, "clip: sólo su trozo, muestra a muestra", juce::String (p->getSample()->length) + " muestras, " + juce::String (worst, 9));
    check (value (P::LoopBpm) == 100.0f && std::abs (p->loopBeatsNow() - 8.0) < 0.02, "clip: el tempo de su warp queda en BPM original", juce::String (value (P::LoopBpm)) + " BPM, " + juce::String (p->loopBeatsNow(), 3) + " pulsos");
    check (p->getSample()->name == "Bateria larga" && p->isEdited(), "clip: con el nombre de su archivo, y el audio va dentro del proyecto");

    // saved and opened without its file
    juce::MemoryBlock state;
    p->getStateInformation (state);
    const auto away = folder.getChildFile ("movido.wav");
    file.moveFileTo (away);
    {
        ReanimaProcessor q;
        q.prepareToPlay (rate, 512);
        q.setStateInformation (state.getData(), (int) state.getSize());
        const bool ok = ready (q);
        const float d = ok ? matches (*q.getSample(), 115200, 230400) : 9.0f;
        check (d < 1.0e-4f && q.paramValue (P::LoopBpm) == 100.0f, "clip: al reabrir el proyecto sin el archivo vuelve el mismo trozo y su tempo", juce::String (d, 7));
    }
    send (1, "Movido", path, 1, 2.4, 7.2, 100.0);
    check (p->loadLiveClip().contains ("No se encuentra") && ! p->isLoading() && p->canUndo(), "clip: con el archivo movido después, lo dice y no toca nada");
    away.moveFileTo (file);

    // Deshacer, Rehacer
    p->undo();
    waitFor ([&] { p->serviceMessageThread(); return ! p->isLoading() && p->getSample()->name != "Bateria larga"; });
    check (p->getSample()->name == before->name && p->getSample()->length == before->length && value (P::LoopBpm) == 0.0f && ! p->isEdited(), "clip: Deshacer devuelve el sample de antes", p->getSample()->name);
    p->redo();
    waitFor ([&] { p->serviceMessageThread(); return ! p->isLoading() && p->getSample()->name == "Bateria larga"; });
    check (matches (*p->getSample(), 115200, 230400) < 1.0e-6f && value (P::LoopBpm) == 100.0f, "clip: Rehacer lo vuelve a poner");

    // no warp: no tempo; saved while it is still being analysed
    send (1, "Sin warp", path, 0, 0.0, 1.2, 0);
    press();
    juce::MemoryBlock early;
    p->getStateInformation (early);
    {
        ReanimaProcessor q;
        q.prepareToPlay (rate, 512);
        q.setStateInformation (early.getData(), (int) early.getSize());
        const bool opened = ready (q);
        check (opened && matches (*q.getSample(), 0, 57600) < 1.0e-4f, "clip: guardado a medio analizar, el proyecto lleva el trozo", juce::String (q.getSample()->length));
    }
    ready (*p);
    check (matches (*p->getSample(), 0, 57600) < 1.0e-6f && value (P::LoopBpm) == 0.0f, "clip: sin warp, BPM original en Auto");

    // past the end of the file, too short, and the signal gone
    send (1, "Largo", path, 0, 12.0, 99.0, 0);
    press();
    ready (*p);
    check (matches (*p->getSample(), 576000, 115200) < 1.0e-6f, "clip: si pasa del final del archivo, hasta el final", juce::String (p->getSample()->length));
    send (1, "Nada", path, 0, 1.0, 1.001, 0);
    const auto same = p->getSample();
    check (p->loadLiveClip().contains ("corto") && p->getSample() == same && ! p->isLoading(), "clip: uno de 1 ms no se carga y lo dice");
    waitFor ([&] { return ! button->isVisible(); }, 6000);
    const auto why = p->loadLiveClip();
    // (the same sound: the complete analysis of the last clip may have taken the place of the quick one meanwhile)
    const bool stays = p->getSample()->name == same->name && matches (*p->getSample(), 576000, 115200) < 1.0e-6f;
    check (! button->isVisible() && stays && why.contains ("Falta MASTER LINK"), "clip: sin señal el botón se va y el sample se queda",
           juce::String (button->isVisible() ? "botón visible; " : "") + (stays ? "" : "otro sample; ") + why);

    editor.reset();
    p.reset();
    folder.deleteRecursively();
    std::printf ("%s\n", failures == 0 ? "TODO BIEN" : "HAY FALLOS");
    return failures == 0 ? 0 : 1;
}

int shootManual (const juce::File& out, const juce::File& sampleFile)
{
    ReanimaEditor::offerWelcome = false;
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    // the whole analysis done (the header says "Analizando..." until then)
    const auto settle = [&p]
    {
        waitFor ([&p] { p.serviceMessageThread(); return ! p.isLoading() && p.getSample() != nullptr && p.getSample()->forAllEngines; }, 60000);
        waitFor ([&p] { p.serviceMessageThread(); return p.getSample()->loopInfo.likely || p.engineAdvice().why.isNotEmpty(); }, 15000);
        wait (300);
        p.serviceMessageThread();
    };
    p.loadSampleNow (sampleFile);
    settle();

    const auto set = [&p] (int index, float value)
    {
        if (auto* param = p.apvts.getParameter (P::defs()[(size_t) index].id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };
    const auto play = [&p] (int note, int blocks)
    {
        juce::AudioBuffer<float> buf (2, 512);
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0 && note >= 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
            p.processBlock (buf, midi);
        }
    };

    // the effects before the window: the FX page only refreshes its slots while it is on screen
    p.setFxSlotType (0, Fx::Distortion);
    p.setFxSlotType (1, Fx::EQ);
    p.setFxSlotType (2, Fx::Reverb);
    p.setFxSlotType (P::fxMainSlots, Fx::Delay);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
    editor->setVisible (true);
    auto* tabs = findChild<juce::TabbedComponent> (*editor);
    auto* reanima = dynamic_cast<ReanimaEditor*> (editor.get());
    if (tabs == nullptr || reanima == nullptr)
        return 1;
    // the pictures of the manual at the design size: CHD's keyboard (open with its tab on) gets its own picture
    reanima->showChdPanel (false);
    editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);

    juce::DynamicObject::Ptr places = new juce::DynamicObject();
    const auto shot = [&] (const juce::String& name)
    {
        wait (250);
        const auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
        auto file = out.getChildFile (name + ".png");
        file.deleteFile();
        {
            juce::FileOutputStream os (file);
            juce::PNGImageFormat().writeImageToStream (img, os);
        }
        // the visible panels of this picture, in the window's own units (twice that in the picture)
        juce::DynamicObject::Ptr panels = new juce::DynamicObject();
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            for (auto* ch : c.getChildren())
            {
                if (! ch->isVisible())      // the walk only goes into what is visible, so this is visible on the page
                    continue;
                const auto id = ch->getComponentID();
                if (id.startsWith ("s:") || id.startsWith ("fxslot:") || id.startsWith ("mrow:") || id == "fx-editor" || id == "edit-toolbar"
                    || id == "master-valve" || id == "master-meters" || id.startsWith ("p:") || id.startsWith ("tab:"))
                {
                    const auto r = editor->getLocalArea (ch, ch->getLocalBounds());
                    juce::Array<juce::var> box { r.getX(), r.getY(), r.getWidth(), r.getHeight() };
                    panels->setProperty (id, box);
                }
                else if (auto* b = dynamic_cast<juce::Button*> (ch); b != nullptr && dynamic_cast<juce::TabBarButton*> (ch) == nullptr
                         && dynamic_cast<juce::TabBarButton*> (ch->getParentComponent()) == nullptr)     // not the ? of a tab
                {
                    const auto key = "b:" + (b->getButtonText().isNotEmpty() ? b->getButtonText() : b->getName());
                    const auto r = editor->getLocalArea (ch, ch->getLocalBounds());
                    if (key != "b:" && ! panels->hasProperty (key))
                        panels->setProperty (key, juce::Array<juce::var> { r.getX(), r.getY(), r.getWidth(), r.getHeight() });
                }
                else if (dynamic_cast<juce::TabbedButtonBar*> (ch) != nullptr)
                {
                    const auto r = editor->getLocalArea (ch, ch->getLocalBounds());
                    panels->setProperty ("tabs-bar", juce::Array<juce::var> { r.getX(), r.getY(), r.getWidth(), r.getHeight() });
                }
                walk (*ch);
            }
        };
        walk (*editor);
        // the Nueva's four tabs as one bar (the manuals mark it)
        {
            juce::Rectangle<int> bar;
            for (const auto& prop : panels->getProperties())
                if (prop.name.toString().startsWith ("tab:"))
                    if (const auto* a = prop.value.getArray(); a != nullptr && a->size() == 4)
                    {
                        const juce::Rectangle<int> r ((int) (*a)[0], (int) (*a)[1], (int) (*a)[2], (int) (*a)[3]);
                        bar = bar.isEmpty() ? r : bar.getUnion (r);
                    }
            if (! bar.isEmpty())
                panels->setProperty ("tabs-bar", juce::Array<juce::var> { bar.getX(), bar.getY(), bar.getWidth(), bar.getHeight() });
        }
        places->setProperty (name, juce::var (panels.get()));
        std::printf ("  %s\n", name.toRawUTF8());
    };

    // SAMPLE with each engine, a note sounding
    const char* engines[] = { "a", "b", "c", "d", "e", "f" };
    showTab (tabs, OldTab::TabSample);
    for (int e = 0; e < 6; ++e)
    {
        set (P::Engine, (float) e);
        set (P::SustainType, (float) (e == 1 || e == 3 ? P::SustainHold : P::SustainNatural));
        wait (400);
        settle();
        play (57, 40);
        shot (juce::String ("sample_motor_") + engines[e]);
    }
    set (P::Engine, 0.0f);
    set (P::SustainType, (float) P::SustainNatural);
    set (P::RelNoise, 0.5f);
    wait (300);
    play (57, 30);
    shot ("sample_mecanismo");
    set (P::RelNoise, 0.0f);

    // EDICIÓN, with the loop on
    set (P::LoopOn, 1.0f);
    showTab (tabs, OldTab::TabEdit);
    shot ("edicion");
    set (P::LoopOn, 0.0f);

    // FILTRO · MOD: the filter on and moved by ENV 2
    set (P::FltOn, 1.0f);
    set (P::FltFreq, 1200.0f);
    set (P::FltRes, 0.45f);
    set (P::FltEnvAmt, 0.4f);
    showTab (tabs, OldTab::TabFilter);
    play (57, 30);
    shot ("filtro_mod");

    // MATRIZ: the recipes of its guide
    set (P::M1Src, (float) P::SrcLfo1);       set (P::M1Dst, (float) P::DstPitch);  set (P::M1Amt, 0.02f);
    set (P::M2Src, (float) P::SrcEnv2);       set (P::M2Dst, (float) P::DstCutoff); set (P::M2Amt, 0.3f);
    set (P::M3Src, (float) P::SrcVelocity);   set (P::M3Dst, (float) P::DstCutoff); set (P::M3Amt, 0.25f);
    set (P::M4Src, (float) P::SrcExpression); set (P::M4Dst, (float) P::DstVolume); set (P::M4Amt, 0.5f);
    showTab (tabs, OldTab::TabMatrix);
    shot ("matriz");
    reanima->nuevaUi()->showSidechain (true);
    shot ("sidechain");
    reanima->nuevaUi()->showSidechain (false);

    // ARP · SEQ
    set (P::ArpOn, 1.0f);
    set (P::KeySource, 0.0f);
    set (P::KeyRoot, 9.0f);
    set (P::KeyScale, 1.0f);
    showTab (tabs, OldTab::TabArp);
    {
        // PROGRESIÓN with something in it (29-12-2026: its line of degrees did not fit, and no picture showed it):
        // four chords, each held for the time it takes to be noted
        set (P::ArpOn, 0.0f);
        juce::AudioBuffer<float> buf (2, 512);
        const int chords[4][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } };
        for (const auto& chord : chords)
        {
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
            for (const int n : chord)
                midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.7f), 0);
            p.processBlock (buf, midi);
            wait (900);
        }
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        p.processBlock (buf, midi);
        set (P::ArpOn, 1.0f);
        play (57, 10);
    }
    shot ("arp_seq");
    set (P::ArpOn, 0.0f);

    // CHD and its keyboard (09-12-2026): CHD on, the keyboard open, Dis held (button La1... Mi2) and the degree Re3
    {
        set (P::ChdOn, 1.0f);
        reanima->showChdPanel (true);
        wait (200);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);            // the La2 of the pictures before, let go
        p.processBlock (buf, midi);
        play (-1, 10);
        midi.clear();
        midi.addEvent (juce::MidiMessage::noteOn (1, 52, 0.8f), 0);       // Mi2: the button Dis
        midi.addEvent (juce::MidiMessage::noteOn (1, 64, 0.8f), 0);       // Mi3: the third degree
        p.processBlock (buf, midi);
        play (-1, 30);
        shot ("chd_teclado");
        midi.clear();
        midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        p.processBlock (buf, midi);
        play (-1, 30);
        reanima->showChdPanel (false);
        editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
        set (P::ChdOn, 0.0f);
        wait (200);
    }

    // FX: a chain, a bus and MASTER with the valve on
    set (P::FxBus1Send, 0.25f);
    set (P::MstValveOn, 1.0f);
    set (P::MstAmount, 45.0f);
    showTab (tabs, OldTab::TabFx);
    play (57, 40);
    shot ("fx");
    reanima->nuevaUi()->showMaster (true);
    play (57, 40);
    shot ("master");
    // MASTER_COLORES (16-12-2026): the valve in each circuit's colour, on and off, and the correlation bar wide
    if (std::getenv ("MASTER_COLORES") != nullptr)
    {
        set (P::Width, 140.0f);
        for (int circuit = 0; circuit < 3; ++circuit)
        {
            set (P::MstCircuit, (float) circuit);
            set (P::MstValveOn, 1.0f);
            play (57, 40);
            shot (("master_circuito_" + juce::String (circuit)).toRawUTF8());
        }
        set (P::MstValveOn, 0.0f);
        set (P::MstLimiter, (float) P::LimiterDirect);
        play (57, 40);
        shot ("master_valvula_apagada_directo");
        set (P::MstLimiter, (float) P::LimiterTruePeak);
        set (P::Width, 100.0f);
        return 0;
    }
    reanima->nuevaUi()->showMaster (false);

    // STEP FX (06-12-2026): its lanes drawn (dice), on, a note playing (the playheads)
    {
        StepFx::Pattern pattern;
        juce::Random rng (11);
        pattern.lane[2].target = StepFx::DelaySend;
        pattern.lane[1].length = 12;
        pattern.lane[0].glide = 0.3f;
        for (int k = 0; k < StepFx::numLanes; ++k)
            StepFx::generate (pattern, k, rng);
        p.setStepFxPattern (pattern);
        set (P::StepFxOn, 1.0f);
        showTab (tabs, OldTab::TabStepFx);
        play (57, 30);
        shot ("step_fx");
        set (P::StepFxOn, 0.0f);
        p.setStepFxPattern (StepFx::Pattern());
    }

    // 06-12-2026: the presets' menus on the title lines (a preset chosen), and the save dialog with its two boxes
    {
        const auto presetMenu = [&] (const char* tip) -> juce::ComboBox*
        {
            juce::ComboBox* found = nullptr;
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                for (auto* ch : c.getChildren())
                {
                    if (! ch->isVisible())          // only into what is visible: the page shown
                        continue;
                    if (auto* box = dynamic_cast<juce::ComboBox*> (ch); box != nullptr && box->getTooltip().contains (juce::String::fromUTF8 (tip)))
                        found = box;
                    walk (*ch);
                }
            };
            walk (*editor);
            return found;
        };
        p.applyStepFxPreset (12);
        showTab (tabs, OldTab::TabStepFx);
        play (57, 30);
        shot ("step_fx_preset");
        {
            auto* menu = presetMenu ("Presets de STEP FX");
            check (menu != nullptr && menu->getText() == PatternPresets::stepFx()[12].name && menu->getNumItems() == (int) PatternPresets::stepFx().size()
                       && menu->getTooltip().contains (PatternPresets::stepFx()[12].why),
                   P::u8 ("STEP FX: el menú de presets está en su pestaña y muestra el elegido"), menu != nullptr ? menu->getText() + ", " + juce::String (menu->getNumItems()) + " presets" : "no está");
        }
        set (P::StepFxOn, 0.0f);
        p.setStepFxPattern (StepFx::Pattern());
        p.applyArpPreset (21);
        showTab (tabs, OldTab::TabArp);
        shot ("arp_seq_preset");
        {
            auto* menu = presetMenu ("Presets de ARP");
            check (menu != nullptr && menu->getText() == PatternPresets::arp()[21].name && menu->getNumItems() == (int) PatternPresets::arp().size()
                       && menu->getTooltip().contains (PatternPresets::arp()[21].why),
                   P::u8 ("ARP · SEQ: el menú de presets está en su pestaña y muestra el elegido"), menu != nullptr ? menu->getText() + ", " + juce::String (menu->getNumItems()) + " presets" : "no está");
            // two submenus, Arpegiador and Secuenciador, each with its categories and 100 presets
            juce::StringArray tops;
            if (menu != nullptr)
                for (juce::PopupMenu::MenuItemIterator it (*menu->getRootMenu()); it.next();)
                {
                    int n = 0;
                    if (auto* sub = it.getItem().subMenu.get())
                        for (juce::PopupMenu::MenuItemIterator in (*sub, true); in.next();)
                            n += in.getItem().itemID != 0 ? 1 : 0;
                    tops.add (it.getItem().text.upToFirstOccurrenceOf ("  (", false, false) + " " + juce::String (n));
                }
            check (tops.joinIntoString (", ") == "Arpegiador 122, Secuenciador 222",
                   P::u8 ("ARP · SEQ: el menú se divide en Arpegiador y Secuenciador (122 y 222 presets desde los géneros del 17-12-2026)"), tops.joinIntoString (", "));
            // 17-12-2026: in each, the first categories as they were, then Urbano and Electrónica with the genres
            juce::StringArray inner;
            if (menu != nullptr)
                for (juce::PopupMenu::MenuItemIterator it (*menu->getRootMenu()); it.next();)
                    if (auto* sub = it.getItem().subMenu.get())
                    {
                        juce::StringArray names;
                        for (juce::PopupMenu::MenuItemIterator in (*sub); in.next();)
                            if (in.getItem().subMenu != nullptr)
                            {
                                auto n = in.getItem().text.upToFirstOccurrenceOf ("  (", false, false);
                                if (n == "Urbano" || n == P::u8 ("Electrónica"))
                                {
                                    int genres = 0;
                                    for (juce::PopupMenu::MenuItemIterator g (*in.getItem().subMenu); g.next();)
                                        genres += g.getItem().subMenu != nullptr ? 1 : 0;
                                    n << " " << genres;
                                }
                                names.add (n);
                            }
                        inner.add (names.joinIntoString ("|"));
                    }
            const bool genresIn = inner.size() == 2 && inner[0].endsWith (P::u8 ("|Urbano 10|Electrónica 9")) && inner[1].endsWith (P::u8 ("|Urbano 10|Electrónica 9"))
                                  && inner[0].startsWith ("Arpegios|") && inner[1].startsWith ("Bajos|");
            check (genresIn, P::u8 ("ARP · SEQ: las categorías de antes siguen igual y detrás van Urbano (10 géneros) y Electrónica (9)"),
                   inner.joinIntoString ("  //  "));
        }
        set (P::ArpOn, 0.0f);
        p.setSeqPattern (StepSeq::Pattern());

        // 07-12-2026: the arrows walk the presets as the menus show them, category after category, both ways
        {
            const auto visibleButton = [&] (const char* tip) -> juce::Button*
            {
                juce::Button* found = nullptr;
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    for (auto* ch : c.getChildren())
                    {
                        if (! ch->isVisible())
                            continue;
                        if (auto* b = dynamic_cast<juce::Button*> (ch); b != nullptr && b->getTooltip() == juce::String::fromUTF8 (tip))
                            found = b;
                        walk (*ch);
                    }
                };
                walk (*editor);
                return found;
            };
            // the general presets: the arrows walk those the menu shows, not the Archivo (only from one of its presets:
            // the user's decision of 13-12-2026; this test still walked it and failed at its door)
            const auto& list = Factory::presets();
            std::vector<int> order;
            for (const int i : Factory::menuOrder())
                if (! list[(size_t) i].archived)
                    order.push_back (i);
            int shownCount = 0;
            for (const auto& preset : list)
                shownCount += preset.archived ? 0 : 1;
            juce::StringArray names;
            for (int i = 0; i < (int) list.size(); ++i)
                names.addIfNotAlreadyThere (juce::String::fromUTF8 (list[(size_t) i].name));
            bool orderOk = (int) order.size() == shownCount && names.size() == (int) list.size();
            for (size_t i = 1; i < order.size(); ++i)
            {
                const auto& cats = Factory::categories();
                const auto rank = [&] (int k) { return (int) (std::find_if (cats.begin(), cats.end(), [&] (const char* c) { return std::strcmp (c, list[(size_t) k].category) == 0; }) - cats.begin()); };
                orderOk = orderOk && rank (order[i]) >= rank (order[i - 1]);
            }
            auto* nextB = visibleButton ("Preset siguiente.");
            auto* prevB = visibleButton ("Preset anterior.");
            int forward = 0, backward = 0, wrongParams = 0, crossings = 0;
            juce::String firstBad;
            if (nextB != nullptr && prevB != nullptr && ! order.empty())
            {
                p.applyFactoryPreset (order.front());
                for (size_t i = 1; i < order.size(); ++i)
                {
                    nextB->onClick();
                    if (p.getPresetName() == ReanimaProcessor::factoryPresetName (order[i]))
                        ++forward;
                    else if (firstBad.isEmpty())
                        firstBad = P::u8 ("tras ") + ReanimaProcessor::factoryPresetName (order[i - 1]) + P::u8 (" vino ") + p.getPresetName();
                    crossings += std::strcmp (list[(size_t) order[i]].category, list[(size_t) order[i - 1]].category) != 0 ? 1 : 0;
                    // the sound loaded is the preset's: every knob as choosing it from the menu leaves it
                    std::vector<float> byArrow, byMenu;
                    for (int k = 0; k < P::FxSlotBase; ++k)
                        byArrow.push_back (p.paramValue (k));
                    p.applyFactoryPreset (order[i]);
                    for (int k = 0; k < P::FxSlotBase; ++k)
                        byMenu.push_back (p.paramValue (k));
                    wrongParams += byArrow != byMenu ? 1 : 0;
                }
                for (size_t i = order.size() - 1; i > 0; --i)
                {
                    prevB->onClick();
                    if (p.getPresetName() == ReanimaProcessor::factoryPresetName (order[i - 1]))
                        ++backward;
                    else if (firstBad.isEmpty())
                        firstBad = P::u8 ("hacia atrás, tras ") + ReanimaProcessor::factoryPresetName (order[i]) + P::u8 (" vino ") + p.getPresetName();
                }
            }
            const int steps = (int) order.size() - 1;
            check (orderOk && forward == steps && backward == steps,
                   P::u8 ("Presets generales: SIGUIENTE y ANTERIOR recorren los ") + juce::String ((int) order.size()) + P::u8 (" en el orden del menú, sin saltos ni repeticiones"),
                   juce::String (forward) + "/" + juce::String (steps) + P::u8 (" adelante, ") + juce::String (backward) + "/" + juce::String (steps)
                       + P::u8 (" atrás, ") + juce::String (crossings) + P::u8 (" cambios de categoría, nombres únicos ") + juce::String (names.size()) + " " + firstBad);
            check (wrongParams == 0, P::u8 ("Presets generales: con las flechas se carga el sonido del preset que se muestra"), juce::String (wrongParams) + P::u8 (" distintos"));
            // from the last preset shown, the next arrow leaves the factory ones (the user's presets, or round to the first);
            // from a preset of the Archivo, the arrows walk the Archivo
            if (nextB != nullptr && ! order.empty())
            {
                p.applyFactoryPreset (order.back());
                nextB->onClick();
                const auto afterLast = p.getPresetName();
                bool outOfArchive = true;
                for (int i = 0; i < (int) list.size(); ++i)
                    if (list[(size_t) i].archived && p.getPresetName() == ReanimaProcessor::factoryPresetName (i))
                        outOfArchive = false;
                std::vector<int> archive;
                for (const int i : Factory::menuOrder())
                    if (list[(size_t) i].archived)
                        archive.push_back (i);
                bool walksArchive = archive.size() < 2;
                if (archive.size() >= 2)
                {
                    p.applyFactoryPreset (archive[0]);
                    nextB->onClick();
                    walksArchive = p.getPresetName() == ReanimaProcessor::factoryPresetName (archive[1]);
                }
                check (outOfArchive && walksArchive, P::u8 ("Presets generales: las flechas no entran en el Archivo, salvo desde uno de sus presets"),
                       P::u8 ("tras el último visible: ") + afterLast);
            }

            // the pattern presets: STEP FX and ARP · SEQ
            for (int kind = 0; kind < 2; ++kind)
            {
                showTab (tabs, kind == 0 ? OldTab::TabStepFx : OldTab::TabArp);
                auto* box = presetMenu (kind == 0 ? "Presets de STEP FX" : "Presets de ARP");
                auto* nb = visibleButton ("Preset siguiente");
                auto* pb = visibleButton ("Preset anterior");
                const int n = kind == 0 ? (int) PatternPresets::stepFx().size() : (int) PatternPresets::arp().size();
                // the menu's order: the ids as the submenus list them
                std::vector<int> menuIds;
                if (box != nullptr)
                    for (juce::PopupMenu::MenuItemIterator it (*box->getRootMenu(), true); it.next();)
                        if (it.getItem().itemID > 0)
                            menuIds.push_back (it.getItem().itemID - 1);
                const auto now = [&] { return kind == 0 ? p.currentStepFxPreset() : p.currentArpPreset(); };
                int fw = 0, bw = 0;
                juce::String bad;
                if (box != nullptr && nb != nullptr && pb != nullptr && (int) menuIds.size() == n)
                {
                    kind == 0 ? p.applyStepFxPreset (menuIds.front()) : p.applyArpPreset (menuIds.front());
                    for (int i = 1; i <= n; ++i)        // once round, back to the first
                    {
                        nb->onClick();
                        if (now() == menuIds[(size_t) (i % n)]) ++fw;
                        else if (bad.isEmpty()) bad = P::u8 ("adelante en ") + juce::String (i);
                    }
                    for (int i = n - 1; i >= 0; --i)
                    {
                        pb->onClick();
                        if (now() == menuIds[(size_t) i]) ++bw;
                        else if (bad.isEmpty()) bad = P::u8 ("atrás en ") + juce::String (i);
                    }
                }
                check (fw == n && bw == n,
                       (kind == 0 ? P::u8 ("STEP FX") : P::u8 ("ARP · SEQ")) + P::u8 (": las flechas recorren los ") + juce::String (n)
                           + P::u8 (" presets en el orden de sus submenús, en los dos sentidos"),
                       juce::String (fw) + "/" + juce::String (n) + P::u8 (" adelante, ") + juce::String (bw) + "/" + juce::String (n) + P::u8 (" atrás ") + bad);
            }
            set (P::StepFxOn, 0.0f);
            p.setStepFxPattern (StepFx::Pattern());
            set (P::ArpOn, 0.0f);
            p.setSeqPattern (StepSeq::Pattern());
        }

        juce::Button* saveButton = nullptr;
        std::function<void (juce::Component&)> findSave = [&] (juce::Component& c)
        {
            for (auto* ch : c.getChildren())
            {
                if (auto* b = dynamic_cast<juce::Button*> (ch); b != nullptr && b->getTooltip().startsWith ("Guarda el sonido actual"))
                    saveButton = b;
                findSave (*ch);
            }
        };
        findSave (*editor);
        if (saveButton != nullptr && saveButton->onClick)
        {
            saveButton->onClick();
            wait (300);
            if (auto* dialog = juce::ModalComponentManager::getInstance()->getModalComponent (0))
            {
                const auto img = dialog->createComponentSnapshot (dialog->getLocalBounds(), true, 2.0f);
                auto file = out.getChildFile ("guardar_preset.png");
                file.deleteFile();
                juce::FileOutputStream os (file);
                juce::PNGImageFormat().writeImageToStream (img, os);
                int boxes = 0;
                std::function<void (juce::Component&)> count = [&] (juce::Component& c)
                {
                    for (auto* ch : c.getChildren())
                    {
                        if (dynamic_cast<juce::ToggleButton*> (ch) != nullptr && ch->isVisible())
                            ++boxes;
                        if (dynamic_cast<juce::ComboBox*> (ch) != nullptr && ch->isVisible())
                            boxes -= 100;
                        count (*ch);
                    }
                };
                count (*dialog);
                check (boxes == 2, P::u8 ("Guardar preset: dos casillas y ningún desplegable"), juce::String (boxes) + " casillas");
                dialog->exitModalState (0);
                wait (200);
            }
        }
    }

    // LOOP Normal and Slice, with a drum loop made here
    showTab (tabs, OldTab::TabSample);
    const auto loopFile = out.getChildFile ("Drum loop 100 bpm.wav");
    {
        constexpr double sr = 48000.0, bpm = 100.0;
        const int n = (int) std::lround (8 * 60.0 / bpm * sr);
        juce::AudioBuffer<float> b (2, n);
        juce::Random rng (5);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr, beat = std::fmod (t, 60.0 / bpm), half = std::fmod (t + 30.0 / bpm, 60.0 / bpm);
            const float v = (float) (0.6 * std::exp (-beat / 0.08) * std::sin (2.0 * juce::MathConstants<double>::pi * 60.0 * beat)
                                     + 0.25 * std::exp (-half / 0.02) * (rng.nextFloat() * 2.0 - 1.0));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        loopFile.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (loopFile);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    p.loadSample (loopFile);
    waitFor ([&] { return ! p.isLoading() && p.getSample() != nullptr && p.getSample()->name == "Drum loop 100 bpm"; });
    settle();
    set (P::PlayMode, (float) P::PlayLoop);
    set (P::LoopKind, (float) P::LoopNormal);
    shot ("loop_normal");
    set (P::LoopKind, (float) P::LoopSlice);
    set (P::SliceBy, (float) P::SliceGrid);
    shot ("loop_slice");
    showTab (tabs, OldTab::TabEdit);
    set (P::SampleAuto, (float) P::AutoGainSlice);
    shot ("edicion_slice");
    set (P::SampleAuto, (float) P::AutoGainOff);

    // back to the note, for the calibration and the guides
    p.loadSampleNow (sampleFile);
    settle();
    set (P::PlayMode, (float) P::PlayOneShot);
    showTab (tabs, OldTab::TabSample);
    wait (300);
    reanima->showCalibration (true);        // from the ? menu (30-11-2026)
    shot ("calibrar_teclado");
    reanima->showCalibration (false);
    reanima->startTabGuide (TabGuides::PageSonido);
    reanima->getGuide().showStep (1);
    shot ("guia_pestana");
    reanima->getGuide().stop();
    reanima->startQuickGuide();
    reanima->getGuide().showStep (4);
    shot ("guia_rapida");
    reanima->getGuide().stop();
    reanima->startWelcome();
    reanima->getGuide().showStep (0);
    shot ("bienvenida");
    reanima->getGuide().stop();

    // Every text of the help, for docs/manual/extraer_ayuda.py: the tooltips of the parameters and effects, and the tours.
    {
        juce::DynamicObject::Ptr help = new juce::DynamicObject();
        juce::Array<juce::var> params;
        for (int i = 0; i < P::FxSlotBase; ++i)
        {
            juce::DynamicObject::Ptr o = new juce::DynamicObject();
            o->setProperty ("id", P::defs()[(size_t) i].id);
            o->setProperty ("nombre", P::u8 (P::defs()[(size_t) i].name));
            o->setProperty ("opciones", P::u8 (P::defs()[(size_t) i].choices));
            o->setProperty ("ayuda", Help::forParam (i));
            params.add (juce::var (o.get()));
        }
        help->setProperty ("parametros", params);
        juce::Array<juce::var> fx;
        for (int type = 1; type < Fx::NumTypes; ++type)
        {
            juce::DynamicObject::Ptr o = new juce::DynamicObject();
            o->setProperty ("nombre", juce::String::fromUTF8 (Fx::spec (type).name));
            o->setProperty ("ayuda", Help::forFxType (type));
            juce::Array<juce::var> ps;
            for (int k = 0; k < (int) Fx::spec (type).params.size(); ++k)
                ps.add (juce::Array<juce::var> { juce::String::fromUTF8 (Fx::spec (type).params[(size_t) k].name), Help::forFxParam (type, k) });
            o->setProperty ("parametros", ps);
            fx.add (juce::var (o.get()));
        }
        help->setProperty ("efectos", fx);
        const auto tour = [&] (const juce::String& name)
        {
            auto& g = reanima->getGuide();
            juce::Array<juce::var> steps;
            for (int s = 0; s < g.stepCount(); ++s)
            {
                const auto& st = g.stepAt (s);
                juce::DynamicObject::Ptr o = new juce::DynamicObject();
                o->setProperty ("titulo", st.title);
                o->setProperty ("lema", st.motto);
                o->setProperty ("texto", st.text);
                o->setProperty ("nivel", st.level);
                o->setProperty ("pruebalo", st.action);
                o->setProperty ("resultado", st.expect);
                o->setProperty ("para_empezar", st.tip);
                steps.add (juce::var (o.get()));
            }
            help->setProperty (name, steps);
            g.stop();
        };
        reanima->startWelcome();
        tour ("bienvenida");
        reanima->startQuickGuide();
        tour ("guia_rapida");
        for (int t = 0; t < TabGuides::numPages; ++t)
        {
            reanima->startTabGuide (t);
            tour ("guia_" + TabGuides::tabName (t));
        }
        // the other tooltips of the window (buttons, drawings, meters), with the component's ID or text
        juce::Array<juce::var> others;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            for (auto* ch : c.getChildren())
            {
                if (auto* t = dynamic_cast<juce::TooltipClient*> (ch))
                {
                    const auto tip = t->getTooltip();
                    if (tip.isNotEmpty() && ! ch->getComponentID().startsWith ("p:"))
                    {
                        auto* b = dynamic_cast<juce::Button*> (ch);
                        others.add (juce::Array<juce::var> { b != nullptr && b->getButtonText().isNotEmpty() ? b->getButtonText()
                                                                                                             : ch->getComponentID().isNotEmpty() ? ch->getComponentID() : ch->getName(),
                                                             tip });
                    }
                }
                walk (*ch);
            }
        };
        // (the Nueva's pages, Editar open and closed; the pages the panels were built on are never shown)
        for (int t = 0; t < OldTab::numTabs; ++t)
        {
            showTab (tabs, t);
            wait (100);
            walk (*reanima->nuevaUi());
        }
        help->setProperty ("otros", others);
        out.getChildFile ("ayuda.json").replaceWithText (juce::JSON::toString (juce::var (help.get())));
    }
    out.getChildFile ("secciones.json").replaceWithText (juce::JSON::toString (juce::var (places.get())));
    editor.reset();
    return 0;
}
}

#include "UiLiveChecks.h"

// historial (08-12-2026): every control the user can reach, tab by tab, moved once; what it changed must come back
// exactly with Deshacer and go again with Rehacer (the parameters and the state's own texts: patterns, slices, hits,
// SYNC DAW, the preset's name). Controls that change nothing (tabs, help, views) are listed, not judged.
struct HistoryState
{
    std::vector<float> params;
    juce::StringArray props;
};

HistoryState historyState (ReanimaProcessor& p)
{
    HistoryState s;
    for (int i = 0; i < P::Count; ++i)
        s.params.push_back (p.paramValue (i));
    for (const char* id : { "seqPattern", "stepFxPattern", "sliceMarks", "sliceOrder", "hitEdits", "presetName", "keySync" })
        s.props.add (p.apvts.state.getProperty (id).toString());
    return s;
}

juce::String historyDiff (const HistoryState& a, const HistoryState& b)
{
    juce::String d;
    int shown = 0;
    for (int i = 0; i < P::Count; ++i)
    {
        const auto& def = P::defs()[(size_t) i];
        const float range = std::max (1.0e-6f, def.max - def.min);
        if (std::abs (a.params[(size_t) i] - b.params[(size_t) i]) > 1.0e-4f * std::max (1.0f, range) && shown++ < 4)
            d << def.id << " " << a.params[(size_t) i] << "->" << b.params[(size_t) i] << "; ";
    }
    static const char* ids[] = { "seqPattern", "stepFxPattern", "sliceMarks", "sliceOrder", "hitEdits", "presetName", "keySync" };
    for (int k = 0; k < a.props.size(); ++k)
        if (a.props[k] != b.props[k])
            d << ids[k] << "; ";
    return d;
}

juce::String controlName (juce::Component& c)
{
    juce::String n;
    if (auto* b = dynamic_cast<juce::Button*> (&c)) n = b->getButtonText();
    if (n.isEmpty() && dynamic_cast<juce::ComboBox*> (&c) != nullptr) n = "combo " + dynamic_cast<juce::ComboBox*> (&c)->getText();
    if (n.isEmpty()) n = c.getName();
    if (n.isEmpty()) n = c.getComponentID();
    if (n.isEmpty())
        if (auto* t = dynamic_cast<juce::SettableTooltipClient*> (&c))
            n = t->getTooltip().upToFirstOccurrenceOf (":", false, false).substring (0, 30);
    return n.isEmpty() ? juce::String ("(sin nombre)") : n;
}

// 08-12-2026: the other direction. The host moves every parameter (automation: no gesture) and every control bound to
// one (a knob, a switch, a menu: componentID "p:<index>", on every tab, shown or not) must show the new value.
int sweepAutomation (ReanimaProcessor& p)
{
    ReanimaEditor::offerWelcome = false;
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);
    wait (500);
    std::vector<juce::Component*> bound;
    std::set<juce::Component*> seen;
    std::function<void (juce::Component&)> collect = [&] (juce::Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (ch->getComponentID().startsWith ("p:") && seen.insert (ch).second)
                bound.push_back (ch);
            collect (*ch);
        }
    };
    // every tab once (a page may build its controls when first shown)
    if (auto* tabs = findChild<juce::TabbedComponent> (*editor))
        for (int t = 0; t < tabs->getNumTabs(); ++t)
        {
            showTab (tabs, t);
            wait (150);
            collect (*editor);
        }
    collect (*editor);
    juce::Random rng (812);
    int good = 0;
    juce::StringArray wrong;
    std::set<int> params;
    for (auto* c : bound)
    {
        const int index = c->getComponentID().fromFirstOccurrenceOf ("p:", false, false).getIntValue();
        if (index < 0 || index >= P::Count)
            continue;
        auto* param = p.apvts.getParameter (P::defs()[(size_t) index].id);
        if (param == nullptr)
            continue;
        params.insert (index);
        const float before = param->getValue();
        float target = rng.nextFloat();
        if (const auto steps = param->getNumSteps(); steps > 1 && steps < 1000)
            target = (float) ((juce::roundToInt (before * (float) (steps - 1)) + 1 + rng.nextInt (steps - 1)) % steps) / (float) (steps - 1);
        if (std::abs (target - before) < 0.05f)
            target = before < 0.5f ? 0.9f : 0.1f;
        param->setValueNotifyingHost (target);          // the host's automation: no gesture
        wait (60);
        const float value = p.paramValue (index);
        bool ok = true;
        juce::String shown;
        if (auto* knob = dynamic_cast<Knob*> (c))
        {
            const double range = std::max (1.0e-6, knob->slider.getMaximum() - knob->slider.getMinimum());
            ok = std::abs (knob->slider.getValue() - value) <= 0.002 * range + 1.0e-6;
            shown = juce::String (knob->slider.getValue(), 4);
        }
        else if (auto* toggle = dynamic_cast<Toggle*> (c))
        {
            ok = toggle->button.getToggleState() == (value > 0.5f);
            shown = toggle->button.getToggleState() ? "on" : "off";
        }
        else if (auto* choice = dynamic_cast<Choice*> (c))
        {
            ok = choice->box.getSelectedItemIndex() == juce::roundToInt (value);
            shown = juce::String (choice->box.getSelectedItemIndex());
        }
        else if (auto* button = dynamic_cast<juce::Button*> (c))
        {
            ok = button->getToggleState() == (value > 0.5f);
            shown = button->getToggleState() ? "on" : "off";
        }
        else
            continue;
        if (ok)
            ++good;
        else if (wrong.size() < 30)
            wrong.add (juce::String (P::defs()[(size_t) index].id) + " param " + juce::String (value, 3) + " shown " + shown);
        param->setValueNotifyingHost (before);
        wait (20);
    }
    check (wrong.isEmpty() && good > 200, "automatización: cada control enlazado a un parámetro muestra el valor que pone el host",
           juce::String (good) + " controles, " + juce::String ((int) params.size()) + " parámetros; " + wrong.joinIntoString (", "));
    juce::String without;
    for (int i = 0; i < P::FxSlotBase; ++i)
        if (params.count (i) == 0)
            without << P::defs()[(size_t) i].id << " ";
    std::printf ("(info) sin control enlazado por su identificador: %s\n", without.toRawUTF8());
    editor.reset();
    std::printf ("\n%d fallos\n", failures);
    return failures == 0 ? 0 : 1;
}

// 16-12-2026: the same with the Nueva, both ways. Every control bound to a parameter on the Nueva's four pages and in
// its MASTER drawer: (1) the host moves the parameter and the control shows it; (2) the control is moved as by hand
// (its slider, switch or menu, with notification) and the parameter takes the value.
int sweepNueva (ReanimaProcessor& p)
{
    ReanimaEditor::offerWelcome = false;
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* ed = dynamic_cast<ReanimaEditor*> (editor.get());
    if (ed == nullptr || ed->nuevaUi() == nullptr)
        return 1;
    editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);
    wait (500);
    auto& nu = *ed->nuevaUi();
    std::vector<juce::Component*> bound;
    std::set<juce::Component*> seen;
    std::function<void (juce::Component&)> collect = [&] (juce::Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (ch->getComponentID().startsWith ("p:") && seen.insert (ch).second)
                bound.push_back (ch);
            collect (*ch);
        }
    };
    for (int pg = 0; pg < NuevaUi::numPages; ++pg)
    {
        nu.setPage (pg);
        wait (120);
        collect (nu);
    }
    nu.showMaster (true);
    wait (120);
    collect (nu);
    nu.showMaster (false);
    nu.setPage (NuevaUi::Sonido);
    wait (100);

    juce::Random rng (1612);
    int hostGood = 0, handGood = 0, tried = 0;
    juce::StringArray hostWrong, handWrong;
    std::set<int> params;
    for (auto* c : bound)
    {
        const int index = c->getComponentID().fromFirstOccurrenceOf ("p:", false, false).getIntValue();
        if (index < 0 || index >= P::Count)
            continue;
        auto* param = p.apvts.getParameter (P::defs()[(size_t) index].id);
        if (param == nullptr)
            continue;
        params.insert (index);
        const float before = param->getValue();
        const auto pick = [&]
        {
            float target = rng.nextFloat();
            if (const auto steps = param->getNumSteps(); steps > 1 && steps < 1000)
                target = (float) ((juce::roundToInt (param->getValue() * (float) (steps - 1)) + 1 + rng.nextInt (steps - 1)) % steps) / (float) (steps - 1);
            if (std::abs (target - param->getValue()) < 0.05f)
                target = param->getValue() < 0.5f ? 0.9f : 0.1f;
            return target;
        };
        // (1) the host
        param->setValueNotifyingHost (pick());
        wait (50);
        float value = p.paramValue (index);
        bool ok = true, known = true;
        juce::String shown;
        if (auto* knob = dynamic_cast<Knob*> (c))
        {
            const double range = std::max (1.0e-6, knob->slider.getMaximum() - knob->slider.getMinimum());
            ok = std::abs (knob->slider.getValue() - value) <= 0.002 * range + 1.0e-6;
            shown = juce::String (knob->slider.getValue(), 4);
        }
        else if (auto* toggle = dynamic_cast<Toggle*> (c))
            ok = toggle->button.getToggleState() == (value > 0.5f);
        else if (auto* choice = dynamic_cast<Choice*> (c))
            ok = choice->box.getSelectedItemIndex() == juce::roundToInt (value);
        else if (auto* button = dynamic_cast<juce::Button*> (c))
            ok = button->getToggleState() == (value > 0.5f);
        else
            known = false;
        if (! known)
        {
            param->setValueNotifyingHost (before);
            continue;
        }
        ++tried;
        if (ok)
            ++hostGood;
        else if (hostWrong.size() < 30)
            hostWrong.add (juce::String (P::defs()[(size_t) index].id) + " " + juce::String (value, 3) + "/" + shown);

        // (2) by hand: the control moved, the parameter follows
        bool handOk = true;
        juce::String detail;
        if (auto* knob = dynamic_cast<Knob*> (c))
        {
            const double lo = knob->slider.getMinimum(), hi = knob->slider.getMaximum();
            const double now = knob->slider.getValue();
            const double target = std::abs (now - lo) > std::abs (hi - now) ? lo + (hi - lo) * 0.2 : lo + (hi - lo) * 0.8;
            knob->slider.setValue (target, juce::sendNotificationSync);
            wait (30);
            const double range = std::max (1.0e-6, hi - lo);
            handOk = std::abs ((double) p.paramValue (index) - knob->slider.getValue()) <= 0.01 * range + 1.0e-6
                     && std::abs (knob->slider.getValue() - now) > 0.05 * range;
            detail = juce::String (p.paramValue (index), 3) + " vs " + juce::String (knob->slider.getValue(), 3);
        }
        else if (auto* choice = dynamic_cast<Choice*> (c))
        {
            const int n = choice->box.getNumItems();
            if (n > 1)
            {
                const int next = (choice->box.getSelectedItemIndex() + 1) % n;
                choice->box.setSelectedItemIndex (next, juce::sendNotificationSync);
                wait (30);
                handOk = juce::roundToInt (p.paramValue (index)) == next;
                detail = juce::String (p.paramValue (index), 2) + " vs " + juce::String (next);
            }
        }
        else
        {
            auto* b = dynamic_cast<Toggle*> (c) != nullptr ? &dynamic_cast<Toggle*> (c)->button : dynamic_cast<juce::Button*> (c);
            const bool was = p.paramValue (index) > 0.5f;
            b->setToggleState (! was, juce::sendNotificationSync);
            wait (30);
            handOk = (p.paramValue (index) > 0.5f) != was;
            detail = was ? "on->on" : "off->off";
        }
        if (handOk)
            ++handGood;
        else if (handWrong.size() < 30)
            handWrong.add (juce::String (P::defs()[(size_t) index].id) + " " + detail);
        param->setValueNotifyingHost (before);
        wait (15);
    }
    check (hostWrong.isEmpty() && hostGood > 200, "Nueva: cada control muestra el valor que pone el host",
           juce::String (hostGood) + " de " + juce::String (tried) + " controles, " + juce::String ((int) params.size()) + " parámetros; " + hostWrong.joinIntoString (", "));
    check (handWrong.isEmpty() && handGood > 200, "Nueva: mover cada control cambia su parámetro",
           juce::String (handGood) + " de " + juce::String (tried) + "; " + handWrong.joinIntoString (", "));
    juce::String without;
    for (int i = 0; i < P::FxSlotBase; ++i)
        if (params.count (i) == 0)
            without << P::defs()[(size_t) i].id << " ";
    std::printf ("(info) parámetros sin control en la Nueva por su identificador: %s\n", without.toRawUTF8());
    editor.reset();
    std::printf ("\n%d fallos\n", failures);
    return failures == 0 ? 0 : 1;
}

int sweepHistory (ReanimaProcessor& p, const juce::File& out)
{
    ReanimaEditor::offerWelcome = false;
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);
    wait (500);
    const auto settle = [&p] { wait (150); waitFor ([&p] { return ! p.isLoading() && ! p.isRolling (-1); }, 20000); wait (300); };     // (a die works in the background; a step closes 250 ms after the last touch)
    const auto same = [] (const HistoryState& a, const HistoryState& b) { return historyDiff (a, b).isEmpty(); };
    // what opens a window, a file or the browser, or is the history itself, is left out
    const juce::StringArray skip { "cargar", "guardar", "arrastrar", "deshacer", "rehacer", "exportar", "explorar", "borrar preset",
                                   "eliminar", "calibr", "?" };
    int restored = 0, failed = 0;
    juce::StringArray unchanged, failures;
    std::set<juce::Component*> done;
    const auto sweep = [&] (juce::Component& root, const juce::String& where, int page)
    {
        std::vector<juce::Component::SafePointer<juce::Component>> controls;
        std::function<void (juce::Component&)> collect = [&] (juce::Component& c)
        {
            for (auto* ch : c.getChildren())
            {
                if (! ch->isShowing() || ! ch->isEnabled())
                    continue;
                if (dynamic_cast<juce::TabbedButtonBar*> (ch) != nullptr)
                    continue;
                if (dynamic_cast<juce::Slider*> (ch) != nullptr || dynamic_cast<juce::Button*> (ch) != nullptr || dynamic_cast<juce::ComboBox*> (ch) != nullptr)
                {
                    if (done.count (ch) == 0)
                        controls.push_back (ch);
                    continue;           // a ComboBox's own label, a Slider's own text box: not separate controls
                }
                collect (*ch);
            }
        };
        collect (root);
        for (auto& pointer : controls)
        {
            // one before it may have gone to another page, or closed what this one is in
            if (pointer != nullptr && ! pointer->isShowing())
                showTab (editor.get(), page);
            auto* c = pointer.getComponent();
            if (c == nullptr || ! c->isShowing() || ! done.insert (c).second)
                continue;
            const auto name = controlName (*c);
            bool skipped = false;
            for (const auto& s : skip)
                skipped = skipped || name.toLowerCase().contains (s) || c->getName().toLowerCase().contains (s);
            if (skipped || ! c->isShowing() || ! c->isEnabled())
                continue;
            settle();
            const auto before = historyState (p);
            if (auto* s = dynamic_cast<juce::Slider*> (c))
            {
                juce::MouseWheelDetails w {};
                w.deltaY = 0.35f;
                const auto at = s->getLocalBounds().getCentre().toFloat();
                s->mouseWheelMove (mouseAt (*s, at, at, {}), w);
            }
            else if (auto* b = dynamic_cast<juce::Button*> (c))
                b->triggerClick();
            else if (auto* box = dynamic_cast<juce::ComboBox*> (c))
            {
                if (box->getNumItems() < 2)
                    continue;
                box->setSelectedItemIndex ((box->getSelectedItemIndex() + 1) % box->getNumItems(), juce::sendNotificationSync);
            }
            wait (80);
            settle();
            // a popup menu or a window it opened: closed
            juce::PopupMenu::dismissAllActiveMenus();
            for (int k = juce::Desktop::getInstance().getNumComponents(); --k >= 0;)
                if (auto* top = juce::Desktop::getInstance().getComponent (k); top != nullptr && top != editor.get() && top->isOnDesktop()
                        && dynamic_cast<juce::TooltipWindow*> (top) == nullptr)
                    top->setVisible (false);
            const auto after = historyState (p);
            const juce::String label = where + ": " + name;
            if (same (before, after))
            {
                unchanged.add (label);
                continue;
            }
            const bool undid = p.undo();
            settle();
            const auto back = historyState (p);
            const bool redid = p.redo();
            settle();
            const auto again = historyState (p);
            const bool ok = undid && same (back, before) && redid && same (again, after);
            p.undo();
            settle();
            if (ok)
                ++restored;
            else
            {
                ++failed;
                failures.add (label + (undid ? "" : " [sin paso]") + " deshacer: " + historyDiff (before, back) + " rehacer: " + historyDiff (after, again));
            }
        }
    };
    // every page of the window, each with what it shows (the controls common to all, once: «done»)
    const char* pageNames[] { "SONIDO", "EDICIÓN", "FILTRO", "MATRIZ", "ARP · SEQ", "FX", "STEP FX" };
    for (int t = 0; t < OldTab::numTabs; ++t)
    {
        showTab (editor.get(), t);
        wait (250);
        sweep (*editor, juce::String::fromUTF8 (pageNames[t]), t);
    }
    juce::String report;
    report << "controles que cambian el estado: " << (restored + failed) << ", restaurados exactos: " << restored << ", fallos: " << failed << "\n";
    for (const auto& f : failures) report << "  FALLO " << f << "\n";
    report << "sin cambio de estado (" << unchanged.size() << "):\n";
    for (const auto& u : unchanged) report << "  " << u << "\n";
    out.getChildFile ("historial.txt").replaceWithText (report);
    check (failed == 0 && restored > 100, "historial: cada control que cambia algo se deshace y rehace exacto",
           juce::String (restored) + " bien, " + juce::String (failed) + " mal, " + juce::String (unchanged.size()) + " sin cambio");
    editor.reset();
    return failures.isEmpty() ? 0 : 1;
}


// CHD's keyboard panel (09-12-2026): it opens with CHD under everything (the window grows, nothing above moves), and
// it shows what each key does: the keys as they come, CHD's chord, what the voices play (after ARP · SEQ), the pedal,
// HOLD/Latch, the octave, the mouse; and no key is left lit.
int checkChdPanel (const juce::File& sampleFile, const juce::File& out)
{
    std::printf ("\n=== Panel de teclado de CHD ===\n");
    ReanimaEditor::offerWelcome = false;
    // (13-12-2026) the keyboard is a global preference of its own button: the user's, put back at the end
    auto& settings = PresetBar::settingsFile();
    const bool keysBefore = settings.getBoolValue ("keysPanel", true);
    settings.setValue ("keysPanel", true);
    struct PutBack { juce::PropertiesFile& s; bool v; ~PutBack() { s.setValue ("keysPanel", v); s.saveIfNeeded(); } } putBack { settings, keysBefore };
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    waitFor ([&] { return ! p.isLoading(); });
    std::unique_ptr<juce::AudioProcessorEditor> owner (p.createEditor());
    auto* e = dynamic_cast<ReanimaEditor*> (owner.get());
    if (e == nullptr)
        return 1;
    e->setVisible (true);
    wait (100);
    const auto ratio = [&] { return (double) e->getHeight() / e->getWidth(); };
    const double closedRatio = (double) ReanimaEditor::nuevaH / ReanimaEditor::nuevaW;
    const int closedWidth = e->getWidth();
    std::printf ("ventana sin panel: %d x %d\n", e->getWidth(), e->getHeight());
    // the switch of the tab CHD · ARP · SEQ: a click on it opens and closes the panel
    SectionPower* chdSwitch = nullptr;
    std::function<void (juce::Component&)> find = [&] (juce::Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (auto* t = dynamic_cast<SectionPower*> (ch); t != nullptr && t->getComponentID() == "sec:" + juce::String (P::SecChdSeq))
                chdSwitch = t;
            find (*ch);
        }
    };
    find (*e);
    check (chdSwitch != nullptr, "el interruptor de la pestaña CHD · ARP · SEQ existe");
    if (chdSwitch == nullptr)
        return 1;
    // (13-12-2026, the user) the keyboard has a button of its own in the header; the tab's switch no longer moves it
    juce::Button* keysButton = nullptr;
    std::function<void (juce::Component&)> findKeys = [&] (juce::Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (auto* b = dynamic_cast<juce::Button*> (ch); b != nullptr && b->getComponentID() == "keys-panel")
                keysButton = b;
            findKeys (*ch);
        }
    };
    findKeys (*e);
    check (keysButton != nullptr && keysButton->isVisible(), "el botón del teclado está en la cabecera");
    if (keysButton == nullptr)
        return 1;
    const auto clickChd = [&] { chdSwitch->clickAsUser(); wait (200); };
    const auto clickKeys = [&] { keysButton->triggerClick(); wait (300); };
    {
        // 14-12-2026: enlarged past what the screen holds with the keyboard, closing and opening it shrank the window
        const bool wasShown = keysButton->getToggleState();
        if (! wasShown)
            clickKeys();
        e->toggleFullHeight(); wait (200);
        const int w0 = e->getWidth(), h0 = e->getHeight();
        clickKeys();
        const int w1 = e->getWidth(), h1 = e->getHeight();
        clickKeys();
        const int w2 = e->getWidth(), h2 = e->getHeight();
        check (std::abs (w1 - w0) <= 2 && std::abs (w2 - w0) <= 2 && std::abs (h2 - h0) <= 2 && h1 < h0,
               "teclado cerrado y abierto con la ventana ampliada: el mismo tamaño, solo cambia el alto del teclado",
               juce::String (w0) + "x" + juce::String (h0) + " -> " + juce::String (w1) + "x" + juce::String (h1) + " -> " + juce::String (w2) + "x" + juce::String (h2));
        e->toggleFullHeight(); wait (200);
        if (! wasShown)
            clickKeys();
    }
    {
        // a real mouse click through the window (its peer, as Windows sends it): the keyboard button and a tab answer it
        // (13-12-2026: in Live the window seemed not to take clicks; this tells the plugin from the way the clicks came)
        e->addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar);
        e->setVisible (true);
        wait (300);
        auto* peer = e->getPeer();
        const auto realClick = [&] (juce::Component& target)
        {
            const auto at = e->getLocalPoint (&target, target.getLocalBounds().getCentre()).toFloat();
            const auto pos = peer != nullptr ? peer->globalToLocal (e->localPointToGlobal (at)) : at;
            const auto t = juce::Time::getMillisecondCounter();
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, pos, juce::ModifierKeys(), juce::MouseInputSource::defaultPressure,
                                    juce::MouseInputSource::defaultOrientation, t);
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, pos, juce::ModifierKeys::leftButtonModifier,
                                    juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, t + 5);
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, pos, juce::ModifierKeys(), juce::MouseInputSource::defaultPressure,
                                    juce::MouseInputSource::defaultOrientation, t + 60);
            wait (300);
        };
        if (peer != nullptr)
        {
            const bool before = e->chdPanelOpen();
            const auto under = e->getComponentAt (e->getLocalPoint (keysButton, keysButton->getLocalBounds().getCentre()));
            realClick (*keysButton);
            const bool after = e->chdPanelOpen();
            realClick (*keysButton);
            check (before != after && e->chdPanelOpen() == before, "un clic real de ratón en la ventana llega al botón del teclado (abre y cierra)",
                   juce::String ("bajo el puntero: ") + (under != nullptr ? under->getName() + " / " + under->getComponentID() + " / " + typeid (*under).name() : "nada"));
            auto& bar = *[&]() -> juce::TabbedButtonBar*
            {
                juce::TabbedButtonBar* found = nullptr;
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    for (auto* ch : c.getChildren())
                    {
                        if (auto* b = dynamic_cast<juce::TabbedButtonBar*> (ch))
                            found = b;
                        walk (*ch);
                    }
                };
                walk (*e);
                return found;
            }();
            const int tabBefore = bar.getCurrentTabIndex();
            realClick (*bar.getTabButton (tabBefore == 1 ? 0 : 1));
            check (bar.getCurrentTabIndex() != tabBefore, "un clic real de ratón cambia de pestaña", juce::String (tabBefore) + " -> " + juce::String (bar.getCurrentTabIndex()));
            realClick (*bar.getTabButton (tabBefore));
        }
        else
            check (false, "la ventana tiene peer para los clics reales");
    }
    check (e->chdPanelOpen() && keysButton->getToggleState(), "abierto la primera vez (preferencia global), con el botón encendido");
    clickChd();
    check (e->chdPanelOpen() && p.paramValue (P::SecChdSeq) < 0.5f, "un clic en el interruptor de la pestaña la apaga y el teclado sigue abierto");
    clickChd();
    check (e->chdPanelOpen() && p.paramValue (P::SecChdSeq) > 0.5f, "otro clic la enciende y el teclado sigue igual");
    setValue (p, "secChdSeq", 0.0f);
    wait (400);
    check (e->chdPanelOpen(), "la pestaña apagada por automatización: el teclado no se mueve");
    setValue (p, "secChdSeq", 1.0f);
    wait (100);
    clickKeys();
    check (! e->chdPanelOpen() && ! keysButton->getToggleState() && ! settings.getBoolValue ("keysPanel", true),
           "el botón del teclado lo cierra y se guarda como preferencia global");
    check (p.paramValue (P::SecChdSeq) > 0.5f, "cerrar el teclado no apaga la pestaña CHD · ARP · SEQ");
    check (std::abs (ratio() - closedRatio) < 0.01, "sin panel la ventana tiene su proporción de siempre", juce::String (ratio(), 3));
    const int closedW = e->getWidth();
    juce::ignoreUnused (closedWidth);

    juce::AudioBuffer<float> buf (2, 512);
    const auto run = [&] (juce::MidiBuffer midi, int blocks = 1)
    {
        for (int b = 0; b < blocks; ++b)
        {
            buf.clear();
            p.processBlock (buf, midi);
            midi.clear();
        }
    };
    const auto on = [] (int n, int v = 100) { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) v), 0); return m; };
    const auto off = [] (int n) { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOff (1, n), 0); return m; };
    const auto cc = [] (int c, int v) { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::controllerEvent (1, c, v), 0); return m; };
    const auto bits = [] (const std::uint64_t (&m)[2])
    {
        std::vector<int> v;
        for (int n = 0; n < 128; ++n)
            if ((m[n / 64] >> (n % 64)) & 1u)
                v.push_back (n);
        return v;
    };
    const auto text = [] (const std::vector<int>& v)
    {
        juce::StringArray a;
        for (int n : v)
            a.add (juce::String (n));
        return "[" + a.joinIntoString (" ") + "]";
    };
    const auto none = [&] (const ReanimaProcessor::PanelKeys& k)
    {
        return bits (k.in).empty() && bits (k.chord).empty() && bits (k.playing).empty() && bits (k.held).empty();
    };

    clickKeys();
    run ({}, 2);
    waitFor ([&] { return e->chdPanelOpen(); }, 2000);
    wait (100);
    check (e->chdPanelOpen() && settings.getBoolValue ("keysPanel", false) && p.paramValue (P::ArpOn) < 0.5f && p.paramValue (P::ChdOn) < 0.5f,
           "el botón lo vuelve a abrir sin tocar Arp/Seq ni CHD");
    {
        // a new window opens as the user left it: closed here
        settings.setValue ("keysPanel", false);
        std::unique_ptr<juce::AudioProcessorEditor> second (p.createEditor());
        auto* e2 = dynamic_cast<ReanimaEditor*> (second.get());
        check (e2 != nullptr && ! e2->chdPanelOpen(), "una ventana nueva se abre como se dejó el teclado (cerrado)");
        second.reset();
        settings.setValue ("keysPanel", true);
    }
    {
        // (13-12-2026, the user) CHD off: a sampler's keyboard, a key held, the note names on the Do keys; a picture
        auto* keys = e->chdKeysPanel();
        run (on (64), 2);
        wait (200);
        if (keys != nullptr)
        {
            keys->refreshNow();
            const auto img = keys->createComponentSnapshot (keys->getLocalBounds(), true, 1.0f);
            juce::FileOutputStream os (out.getChildFile ("teclado_sampler.png"));
            os.setPosition (0);
            os.truncate();
            juce::PNGImageFormat().writeImageToStream (img, os);
        }
        check (keys != nullptr && bits (p.panelKeys().playing) == std::vector<int> { 64 }, "con CHD apagado el teclado toca la tecla tal cual, como un sampler",
               text (bits (p.panelKeys().playing)));
        run (off (64), 2);
    }
    setValue (p, "chdOn", 1.0f);
    run ({}, 2);
    wait (300);
    auto* panel = e->chdKeysPanel();
    check (e->chdPanelOpen() && panel != nullptr && panel->isVisible(), "con CHD encendido aparece el panel");
    const double openRatio = (double) (ReanimaEditor::nuevaH + ReanimaEditor::chdPanelHeight) / ReanimaEditor::nuevaW;
    check (std::abs (ratio() - openRatio) < 0.01 && std::abs (e->getWidth() - closedW) <= 2,
           "la ventana crece hacia abajo (mismo ancho, todo lo demás del mismo tamaño)",
           juce::String (e->getWidth()) + " x " + juce::String (e->getHeight()));
    // nothing of the design above lies under the panel
    juce::StringArray under;
    if (panel != nullptr)
        for (auto* c : panel->getParentComponent()->getChildren())
            if (c != panel && c->isVisible() && c->getWidth() < ReanimaEditor::nuevaW && c->getBottom() > ReanimaEditor::nuevaH)
                under.add (c->getName().isEmpty() ? juce::String (typeid (*c).name()) : c->getName());
    check (under.isEmpty(), "ningún control queda debajo del panel", under.joinIntoString (", "));
    check (panel != nullptr && panel->getY() == ReanimaEditor::nuevaH && panel->getHeight() == ReanimaEditor::chdPanelHeight,
           "el panel ocupa su franja propia", panel != nullptr ? panel->getBounds().toString() : juce::String());

    // the keys under the mouse: the first white key is Do1, the view moves an octave with the arrows
    if (panel != nullptr)
    {
        const int firstWhite = panel->keyAtPoint ({ 26.0f + 2.0f + 5.0f, (float) panel->getHeight() - 10.0f });
        check (firstWhite == 36, "la vista empieza en Do1", juce::String (firstWhite));
        panel->setFirstKey (48);
        check (panel->firstKey() == 48, "las flechas mueven la vista una octava", juce::String (panel->firstKey()));
        panel->setFirstKey (36);
    }

    // a degree key: Re3 in Do mayor plays Re menor; up: nothing lit
    run (on (62), 2);
    auto k = p.panelKeys();
    const auto chordRe = bits (k.chord);
    check (bits (k.in) == std::vector<int> { 62 }, "la tecla pulsada se ve como entrada MIDI", text (bits (k.in)));
    check (chordRe.size() >= 3 && bits (k.playing) == chordRe, "el acorde de CHD suena y se ve", text (chordRe) + " / " + text (bits (k.playing)));
    run (off (62), 2);
    check (none (p.panelKeys()), "al soltar no queda ninguna tecla encendida", text (bits (p.panelKeys().playing)));

    // the sustain pedal: the chord kept (dimmer), the key itself up
    run (cc (64, 127));
    run (on (60), 2);
    run (off (60), 2);
    k = p.panelKeys();
    check (bits (k.in).empty() && bits (k.playing).empty() && bits (k.held).size() >= 3, "con el pedal el acorde queda sostenido",
           text (bits (k.held)));
    run (cc (64, 0), 2);
    check (none (p.panelKeys()), "al soltar el pedal se apaga todo", text (bits (p.panelKeys().held)));

    // the buttons in Hold: lit while down
    run (on (49), 2);
    k = p.panelKeys();
    check ((k.buttons & 2) != 0 && bits (k.playing).empty(), "Do#2 enciende el botón Menor (y no suena)", juce::String (k.buttons));
    run (on (67), 2);
    const auto minorChord = bits (p.panelKeys().playing);
    run (off (67), 2);
    run (off (49), 2);
    check (p.panelKeys().buttons == 0 && none (p.panelKeys()), "Hold: al soltar se apaga el botón", juce::String (p.panelKeys().buttons));

    // Latch: Si2 switches it, a press stays on until pressed again
    run (on (59), 2);
    run (off (59), 2);
    waitFor ([&] { return p.paramValue (P::ChdButtons) > 0.5f; }, 2000);
    check (p.paramValue (P::ChdButtons) > 0.5f, "Si2 pasa a Latch");
    run (on (48), 2);
    run (off (48), 2);
    wait (150);
    run ({}, 2);
    check ((p.panelKeys().buttons & 1) != 0, "Latch: el botón Mayor sigue encendido al soltar", juce::String (p.panelKeys().buttons));
    run (on (48), 2);
    run (off (48), 2);
    wait (150);
    run ({}, 2);
    check ((p.panelKeys().buttons & 1) == 0, "Latch: pulsado otra vez se apaga", juce::String (p.panelKeys().buttons));
    run (on (59), 2);
    run (off (59), 2);
    waitFor ([&] { return p.paramValue (P::ChdButtons) < 0.5f; }, 2000);

    // the octave: the same chord an octave up
    run (on (62), 2);
    const auto before = bits (p.panelKeys().playing);
    run (off (62), 2);
    setValue (p, "chdLead", 0.0f);         // (Conducción suave would choose the voicing nearest the chord before)
    setValue (p, "chdOctave", 1.0f);
    run (on (62), 2);
    const auto after = bits (p.panelKeys().playing);
    run (off (62), 2);
    bool up12 = ! before.empty() && before.size() == after.size();
    for (size_t i = 0; up12 && i < before.size(); ++i)
        up12 = after[i] == before[i] + 12;
    check (up12, "Octava +1: el acorde se ve una octava arriba", text (before) + " -> " + text (after));
    setValue (p, "chdOctave", 0.0f);
    setValue (p, "chdLead", 1.0f);

    // two keys at once: the last pressed is the chord, letting it go brings back the first; nothing stays
    run (on (60), 2);
    run (on (65), 2);
    const auto fa = bits (p.panelKeys().playing);
    run (off (65), 2);
    const auto backToDo = bits (p.panelKeys().playing);
    run (off (60), 2);
    check (! fa.empty() && ! backToDo.empty() && fa != backToDo && none (p.panelKeys()), "dos teclas: cada acorde a su tiempo y nada bloqueado",
           text (fa) + " / " + text (backToDo));

    // ARP · SEQ: the chord faint, the step it plays lit, and after the key is let go nothing lit
    setValue (p, "arpOn", 1.0f);
    run ({}, 2);
    run (on (62));
    std::set<int> steps;
    int frames = 0, stepsInChord = 0;
    for (int b = 0; b < 160; ++b)
    {
        run ({});
        k = p.panelKeys();
        for (int n : bits (k.playing))
        {
            steps.insert (n);
            stepsInChord += std::find (chordRe.begin(), chordRe.end(), n) != chordRe.end() ? 1 : 0;
        }
        frames += bits (k.chord) == chordRe ? 1 : 0;
    }
    check (steps.size() >= 2 && frames > 150, "ARP: se ven sus pasos dentro del acorde",
           juce::String ((int) steps.size()) + " notas distintas, acorde visible en " + juce::String (frames) + " de 160 bloques");
    run (off (62));
    run ({}, 40);
    check (none (p.panelKeys()), "ARP: al soltar no queda nada encendido", text (bits (p.panelKeys().playing)));
    // ARP and SEQ without CHD: each step lit as it plays, nothing left after
    setValue (p, "chdOn", 0.0f);
    for (const float mode : { 0.0f, 1.0f })
    {
        setValue (p, "arpMode", mode);
        run ({}, 2);
        juce::MidiBuffer chord;
        for (const int n : { 60, 64, 67 })
            chord.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
        run (chord);
        std::set<int> lit;
        for (int b = 0; b < 160; ++b)
        {
            run ({});
            for (int n : bits (p.panelKeys().playing))
                lit.insert (n);
        }
        juce::MidiBuffer up;
        for (const int n : { 60, 64, 67 })
            up.addEvent (juce::MidiMessage::noteOff (1, n), 0);
        run (up);
        run ({}, 60);
        check (lit.size() >= (mode < 0.5f ? 2u : 1u) && none (p.panelKeys()), mode < 0.5f ? "ARP sin CHD: se iluminan sus pasos y luego nada"
                                                                     : "SEQ sin CHD: se iluminan sus pasos y luego nada",
               juce::String ((int) lit.size()) + " notas distintas");
    }
    setValue (p, "arpMode", 0.0f);
    setValue (p, "chdOn", 1.0f);
    setValue (p, "arpOn", 0.0f);
    run ({}, 2);

    // the mouse: a key clicked plays as if it came from the keyboard
    if (panel != nullptr)
    {
        panel->pressKey (64, 100);
        run ({}, 2);
        k = p.panelKeys();
        check (bits (k.in) == std::vector<int> { 64 } && ! bits (k.playing).empty(), "el ratón toca como el teclado MIDI", text (bits (k.in)));
        // a picture with a chord held and a button on
        run (on (52), 2);
        panel->refreshNow();
        e->resized();
        const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream os (out.getChildFile ("chd_panel.png"));
        os.setPosition (0);
        os.truncate();
        juce::PNGImageFormat().writeImageToStream (img, os);
        panel->pressKey (64, 0);
        run (off (52), 2);
        check (none (p.panelKeys()) && p.panelKeys().buttons == 0, "soltar el ratón apaga la tecla", text (bits (p.panelKeys().in)));
    }

    // All notes off: nothing lit
    run (on (60), 2);
    {
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        run (m, 2);
    }
    run ({}, 2);
    check (none (p.panelKeys()), "All notes off apaga todo", text (bits (p.panelKeys().playing)));

    // the tab off bypasses CHD and ARP · SEQ: a key plays as it comes
    setValue (p, "secChdSeq", 0.0f);
    run ({}, 2);
    run (on (62), 2);
    check (bits (p.panelKeys().playing) == std::vector<int> { 62 }, "pestaña apagada: la tecla suena tal cual, sin acorde",
           text (bits (p.panelKeys().playing)));
    run (off (62), 2);
    setValue (p, "secChdSeq", 1.0f);
    run ({}, 2);
    // the keyboard button closes it and the window is as it was
    clickKeys();
    run ({}, 2);
    waitFor ([&] { return ! e->chdPanelOpen(); }, 2000);
    wait (100);
    check (! e->chdPanelOpen() && std::abs (ratio() - closedRatio) < 0.01 && std::abs (e->getWidth() - closedW) <= 2,
           "al cerrar el teclado la ventana vuelve a su tamaño", juce::String (e->getWidth()) + " x " + juce::String (e->getHeight()));
    check (p.paramValue (P::SecChdSeq) > 0.5f, "la pestaña sigue encendida");
    juce::ignoreUnused (minorChord);
    std::printf ("\n%s\n", failures == 0 ? "PANEL CHD OK" : "PANEL CHD CON FALLOS");
    return failures == 0 ? 0 : 1;
}

// Phase 2 (11-12-2026): tabs switched off dimmed but usable, Altura máxima, a click on a tab closes the Explorer, the
// factory presets without their prefix, and the valve's light.
int checkPhase2 (ReanimaProcessor& p, const juce::File& out)
{
    p.apvts.state.setProperty ("welcomeShown", true, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto* e = dynamic_cast<ReanimaEditor*> (ed.get());
    e->addToDesktop (0);
    e->setVisible (true);
    std::function<juce::Component* (juce::Component&, const std::function<bool (juce::Component&)>&)> find =
        [&] (juce::Component& c, const std::function<bool (juce::Component&)>& f) -> juce::Component*
    {
        for (auto* ch : c.getChildren()) { if (f (*ch)) return ch; if (auto* r = find (*ch, f)) return r; }
        return nullptr;
    };
    auto* tabs = dynamic_cast<juce::TabbedComponent*> (find (*e, [] (juce::Component& c) { return dynamic_cast<juce::TabbedComponent*> (&c) != nullptr; }));
    const auto shot = [&] (const juce::String& name)
    {
        const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream os (out.getChildFile (name + ".png")); os.setPosition (0); os.truncate();
        juce::PNGImageFormat().writeImageToStream (img, os);
        return img;
    };
    const auto brightness = [&] (const juce::Image& img, juce::Rectangle<int> r)
    {
        double sum = 0; int n = 0;
        for (int y = r.getY(); y < r.getBottom(); y += 2) for (int x = r.getX(); x < r.getRight(); x += 2) { { const auto px = img.getPixelAt (x, y); sum += std::max (0.0f, px.getPerceivedBrightness() - Theme::panel.getPerceivedBrightness()); ++n; } }
        return sum / std::max (1, n);
    };
    const char* ids[] = { nullptr, nullptr, "secFilterMod", "secMatrix", "secChdSeq", "secFx", "stepFxOn" };
    wait (400);
    for (int t = 2; t < 7; ++t)
    {
        showTab (tabs, t);
        setValue (p, ids[t], 1.0f); wait (300);
        const auto lit = shot ("fase2_tab" + juce::String (t) + "_on");
        setValue (p, ids[t], 0.0f); wait (300);
        const auto off = shot ("fase2_tab" + juce::String (t) + "_off");
        auto* page = tabs->getTabContentComponent (t);
        auto area = e->getLocalArea (page, page->getLocalBounds());
        auto body = area; if (t == 5) body = area.withHeight (area.getHeight() / 2);
        const double a = brightness (lit, body), b = brightness (off, body);
        check (b < a * 0.75, "pestaña " + juce::String (t) + " apagada: se atenúa", juce::String (a, 3) + " -> " + juce::String (b, 3));
        if (t == 5)
        {
            auto* master = find (*page, [] (juce::Component& c) { return dynamic_cast<MasterPanel*> (&c) != nullptr; });
            const auto m = e->getLocalArea (master, master->getLocalBounds()).reduced (10);
            const double ma = brightness (lit, m), mb = brightness (off, m);
            check (std::abs (ma - mb) < ma * 0.1, "con FX apagado, MASTER no se atenúa", juce::String (ma, 3) + " -> " + juce::String (mb, 3));
        }
        // the controls under it are still reached by the mouse
        auto* knob = find (*page, [&] (juce::Component& c) { return dynamic_cast<juce::Slider*> (&c) != nullptr && c.isShowing() && c.getWidth() > 10; });
        if (knob == nullptr) knob = find (*page, [&] (juce::Component& c) { return dynamic_cast<juce::ComboBox*> (&c) != nullptr && c.isShowing(); });
        auto* hit = knob != nullptr ? e->getComponentAt (e->getLocalPoint (knob, knob->getLocalBounds().getCentre())) : nullptr;
        check (hit != nullptr && (hit == knob || knob->isParentOf (hit)), "pestaña " + juce::String (t) + " apagada: sus controles siguen al alcance del ratón");
        setValue (p, ids[t], t == 6 ? 0.0f : 1.0f);
    }
    // density drawn on the steps
    showTab (tabs, 4);
    setValue (p, "secChdSeq", 1.0f);
    for (const float d : { -0.6f, 0.6f })
    {
        if (auto* prm = p.apvts.getParameter ("arpDensity")) prm->setValueNotifyingHost (0.5f + d * 0.5f);
        StepSeq::Pattern pat; for (int k = 0; k < 16; ++k) pat.value[StepSeq::On][(size_t) k] = k % 2 == 0 ? 1.0f : 0.0f;
        p.setSeqPattern (pat);
        wait (300);
        shot (d < 0 ? "fase2_densidad_menos" : "fase2_densidad_mas");
    }
    // the Explorer: a click on a tab closes it
    auto* folder = dynamic_cast<juce::Button*> (find (*e, [] (juce::Component& c) { return c.getName() == "explorar"; }));
    const auto browser = [&] { return find (*e, [] (juce::Component& c) { return dynamic_cast<SampleBrowser*> (&c) != nullptr; }); };
    for (const int t : { 1, 4 })
    {
        folder->setToggleState (true, juce::dontSendNotification);
        folder->onClick();
        wait (200);
        const bool opened = browser() != nullptr && browser()->isVisible();
        auto* b = tabs->getTabbedButtonBar().getTabButton (t);
        const auto src = juce::Desktop::getInstance().getMainMouseSource();
        const juce::MouseEvent ev (src, { 20.0f, 8.0f }, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, b, b, juce::Time::getCurrentTime(), { 20.0f, 8.0f }, juce::Time::getCurrentTime(), 1, false);
        e->tabClick.mouseDown (ev);          // what the tab's own listener is told
        showTab (tabs, t);
        wait (200);
        check (opened && ! browser()->isVisible() && ! folder->getToggleState(), "el Explorador se abre con la carpeta y se cierra al pulsar otra pestaña");
    }
    // the factory presets' names
    p.applyFactoryPreset (3);
    wait (200);
    const auto wanted = P::u8 (Factory::presets()[3].name);
    auto* nameButton = find (*e, [&] (juce::Component& c) { auto* tb = dynamic_cast<juce::TextButton*> (&c); return tb != nullptr && tb->getButtonText() == wanted; });
    check (nameButton != nullptr, "el preset de fábrica se muestra sin «Fábrica»", wanted);
    check (p.getPresetName() == ReanimaProcessor::factoryPresetName (3), "y por dentro conserva su nombre (favoritos y proyectos anteriores)");
    // EXPORTAR ▾ (14-12-2026): one button with the menu in EDICIÓN, the two old ones gone
    {
        const auto textIs = [] (const juce::String& t)
        {
            return [t] (juce::Component& c) { auto* tb = dynamic_cast<juce::TextButton*> (&c); return tb != nullptr && tb->getButtonText() == t; };
        };
        auto* menuButton = find (*e, [] (juce::Component& c) { return c.getComponentID() == "export-menu"; });
        check (menuButton != nullptr && find (*e, textIs ("EXPORTAR AUDIO")) == nullptr && find (*e, textIs ("EXPORTAR MIDI")) == nullptr,
               "EDICIÓN: un solo botón EXPORTAR \u25be, sin EXPORTAR AUDIO ni EXPORTAR MIDI",
               menuButton != nullptr ? static_cast<juce::TextButton*> (menuButton)->getButtonText() : juce::String ("no está"));
    }
    // (14-12-2026) no «Original» button in the sample card
    {
        auto* original = find (*e, [] (juce::Component& c) { auto* tb = dynamic_cast<juce::TextButton*> (&c); return tb != nullptr && tb->getButtonText() == "Original"; });
        check (original == nullptr, "Cabecera: sin el botón Original", original != nullptr ? juce::String ("sigue") : juce::String ("quitado"));
    }
    // Altura máxima (14-12-2026: no button, the double click on the window's title bar and the size menu)
    check (find (*e, [] (juce::Component& c) { auto* tb = dynamic_cast<juce::TextButton*> (&c); return tb != nullptr && tb->getButtonText().startsWith (P::u8 ("Alt. m")); }) == nullptr,
           "sin el botón «Alt. máx.»");
    const int w0 = e->getWidth(), h0 = e->getHeight();
    e->toggleFullHeight(); wait (200);
    const int w1 = e->getWidth(), h1 = e->getHeight();
    const auto room = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds;
    check (h1 >= h0 && (h1 > room.getHeight() - 60 || w1 >= room.getWidth() - 4) && h1 <= room.getHeight() && std::abs ((double) w1 / h1 - (double) w0 / h0) < 0.01,
           "Altura máxima: todo lo alto que cabe, en proporción", juce::String (w1) + " x " + juce::String (h1) + " en " + juce::String (room.getWidth()) + " x " + juce::String (room.getHeight()));
    e->toggleFullHeight(); wait (200);
    check (std::abs (e->getWidth() - w0) <= 2, "Altura máxima otra vez: el tamaño de antes", juce::String (e->getWidth()));
    // the window given another shape: its sides are a panel's colour
    if (auto* con = e->getConstrainer()) con->setFixedAspectRatio (0.0);
    e->setSize (w0 + 300, h0);
    wait (100);
    const auto wide = shot ("fase2_ancha");
    check (wide.getPixelAt (20, h0 / 2) == Theme::panel, "ventana más ancha: los lados, del color de los paneles", wide.getPixelAt (20, h0 / 2).toString());
    e->setSize (w0, h0);
    // the valve, by Amount
    showTab (tabs, 5);
    auto* valve = find (*e, [] (juce::Component& c) { return c.getComponentID() == "master-valve"; });
    setValue (p, "secFx", 1.0f);
    const auto level = [&] (float on, float amount)
    {
        setValue (p, "mstValveOn", on);
        if (auto* prm = p.apvts.getParameter ("mstAmount")) prm->setValueNotifyingHost (prm->convertTo0to1 (amount));
        wait (1000);
        const auto img = shot ("fase2_valvula_" + juce::String (on > 0 ? "on_" : "off_") + juce::String ((int) amount));
        return brightness (img, e->getLocalArea (valve, valve->getLocalBounds()));
    };
    const double off = level (0, 100), v0 = level (1, 0), v25 = level (1, 25), v50 = level (1, 50), v75 = level (1, 75), v100 = level (1, 100);
    check (v0 > off && v25 > v0 * 1.05 && v50 > v25 * 1.05 && v75 > v50 * 1.05 && v100 > v75 * 1.05, "la válvula: fría apagada, y más luz en todo el recorrido de Amount",
           juce::String (off, 3) + " | " + juce::String (v0, 3) + " " + juce::String (v25, 3) + " " + juce::String (v50, 3) + " " + juce::String (v75, 3) + " " + juce::String (v100, 3));
    std::printf ("\n%s\n", failures == 0 ? "FASE 2 OK" : "FASE 2 CON FALLOS");
    return failures == 0 ? 0 : 1;
}

// 13-12-2026: the note selector of SAMPLE's waveform (MIDI / SONIDO / GRADO), the keyboard's dot, and Trozo ONE SHOT:
// its switch and arrows in Slice's MOTOR panel, and the slice shown as a one shot. Pictures of each, with notes held.
int checkSliceShotUi (const juce::File& out)
{
    std::printf ("\n=== Selector de notas, teclado y Trozo ONE SHOT ===\n");
    ReanimaEditor::offerWelcome = false;
    auto& settings = PresetBar::settingsFile();
    const int infoBefore = settings.getIntValue ("noteInfo", 0);      // the user's choice: put back at the end
    const double rate = 48000.0;
    const int seg = (int) (0.5 * rate), n = 8 * seg;
    juce::AudioBuffer<float> loop (2, n);
    for (int k = 0; k < 8; ++k)
        for (int i = 0; i < seg; ++i)
        {
            const double t = i / rate, hz = 220.0 * std::exp2 (k / 4.0);
            const float v = (float) (0.5 * std::exp (-t / 0.15) * std::sin (2.0 * juce::MathConstants<double>::pi * hz * t));
            loop.setSample (0, k * seg + i, v);
            loop.setSample (1, k * seg + i, v);
        }
    const auto file = out.getChildFile ("Tonos loop 120bpm.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (loop, 0, n);
    }
    ReanimaProcessor p;
    p.prepareToPlay (rate, 512);
    p.loadSampleNow (file);
    waitFor ([&] { return ! p.isLoading(); });
    setValue (p, "playMode", (float) P::PlayLoop);
    setValue (p, "loopKind", (float) P::LoopSlice);
    setValue (p, "sliceBy", (float) P::SliceGrid);
    setValue (p, "sliceDivision", 2.0f);
    std::unique_ptr<juce::AudioProcessorEditor> owner (p.createEditor());
    auto* e = dynamic_cast<ReanimaEditor*> (owner.get());
    if (e == nullptr)
        return 1;
    e->setVisible (true);
    wait (300);
    const auto shoot = [&] (const juce::String& name)
    {
        const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
        auto pic = out.getChildFile (name + ".png");
        pic.deleteFile();
        juce::FileOutputStream os (pic);
        juce::PNGImageFormat().writeImageToStream (img, os);
    };
    std::function<juce::Component* (juce::Component&, const juce::String&)> byId = [&] (juce::Component& c, const juce::String& id) -> juce::Component*
    {
        if (c.getComponentID() == id)
            return &c;
        for (auto* ch : c.getChildren())
            if (auto* f = byId (*ch, id))
                return f;
        return nullptr;
    };
    // (two strips share their IDs: the one of Slice's panel and the one of ONE SHOT's; shown when either is)
    std::function<bool (juce::Component&, const juce::String&)> shownIn = [&] (juce::Component& c, const juce::String& id) -> bool
    {
        if (! c.isVisible() && &c != e)
            return false;
        if (c.getComponentID() == id)
            return true;
        for (auto* ch : c.getChildren())
            if (shownIn (*ch, id))
                return true;
        return false;
    };
    const auto shown = [&] (const juce::String& id) { return shownIn (*e, id); };
    juce::AudioBuffer<float> buf (2, 512);
    const auto run = [&] (juce::MidiBuffer midi, int blocks)
    {
        for (int b = 0; b < blocks; ++b)
        {
            buf.clear();
            p.processBlock (buf, midi);
            midi.clear();
            e->runLiveFrame();      // (no window here: the screen's frames by hand, as the live checks do)
            wait (10);              // as in real time (512 samples: about 10 ms), so the screen follows the notes
        }
    };
    const auto chord = [&] (bool on)
    {
        juce::MidiBuffer m;
        for (const int key : { 60, 64, 67 })
            m.addEvent (on ? juce::MidiMessage::noteOn (1, key, 0.9f) : juce::MidiMessage::noteOff (1, key), 0);
        return m;
    };

    // Slice without the mode: no selector (each key its slice), the switch off in MOTOR
    run (chord (true), 20);
    check (! shown ("note-info-MIDI") && shown ("slice-shot") && shown ("slice-shot-prev"),
           "Slice: sin selector de notas; la franja Trozo esta en el panel MOTOR",
           juce::String ((int) shown ("note-info-MIDI")) + juce::String ((int) shown ("slice-shot")) + juce::String ((int) shown ("slice-shot-prev")));
    if (auto* b = dynamic_cast<juce::Button*> (byId (*e, "slice-shot")))
        check (b->getButtonText() == "Trozo OFF", "la franja empieza apagada: «Trozo OFF»", b->getButtonText());
    shoot ("trozo_1_slice_apagado");
    run (chord (false), 40);

    // the mode on: the slice chosen as a one shot, the selector, ONE SHOT's controls
    if (auto* b = dynamic_cast<juce::Button*> (byId (*e, "slice-shot")))
        b->triggerClick();
    wait (100);
    check (p.shotModeOn() && p.shotPick() >= 1, "un clic en «Trozo OFF» enciende el modo", juce::String (p.shotPick()));
    check (waitFor ([&] { p.serviceMessageThread(); return p.shotChosen() != nullptr; }, 30000), "el trozo elegido se prepara en segundo plano");
    wait (300);
    check (shown ("note-info-MIDI") && shown ("note-info-SONIDO") && shown ("note-info-GRADO"), "Trozo ONE SHOT: el selector MIDI / SONIDO / GRADO esta en el waveform");
    check (shown ("slice-shot-prev") && shown ("slice-shot-next"), "las dos flechas se ven");
    for (const auto& [id, name] : { std::pair<const char*, const char*> { "note-info-MIDI", "trozo_2_midi" }, { "note-info-SONIDO", "trozo_3_sonido" }, { "note-info-GRADO", "trozo_4_grado" } })
    {
        if (auto* b = dynamic_cast<juce::Button*> (byId (*e, id)))
            b->triggerClick();
        wait (100);
        run (chord (true), 20);
        if (auto* wave = findChild<WaveformView> (*e))
            check (wave->playheads.envelopeDots() == 3, juce::String (name) + ": un punto con su etiqueta por nota del acorde", juce::String (wave->playheads.envelopeDots()));
        shoot (name);
        run (chord (false), 40);
    }
    check (settings.getIntValue ("noteInfo", -1) == 2, "la eleccion GRADO se guarda como preferencia global");
    const int before = p.shotPick();
    if (auto* b = dynamic_cast<juce::Button*> (byId (*e, "slice-shot-next")))
        b->triggerClick();
    wait (100);
    check (p.shotPick() == before % (int) p.getSlices().size() + 1, "la flecha derecha pasa al trozo siguiente", juce::String (before) + " -> " + juce::String (p.shotPick()));
    waitFor ([&] { p.serviceMessageThread(); return p.shotChosen() != nullptr; }, 30000);
    wait (300);
    shoot ("trozo_5_siguiente");
    // ONE SHOT's engine selector and MOTOR's first row: the strip there too
    check (shown ("slice-shot"), "con el modo encendido la franja sigue en MOTOR (controles de ONE SHOT)");

    // a pitched one shot on SAMPLE (not a loop): the selector, the keyboard's dot
    setValue (p, "sliceShot", 0.0f);
    setValue (p, "playMode", (float) P::PlayOneShot);
    wait (300);
    check (shown ("note-info-MIDI") && ! shown ("slice-shot"), "ONE SHOT normal: el selector esta; la franja Trozo no");
    if (auto* b = dynamic_cast<juce::Button*> (byId (*e, "note-info-SONIDO")))
        b->triggerClick();
    run (chord (true), 20);
    shoot ("trozo_6_oneshot_sonido_teclado");
    run (chord (false), 40);
    setValue (p, "playMode", (float) P::PlayLoop);
    setValue (p, "loopKind", (float) P::LoopNormal);
    wait (300);
    check (! shown ("note-info-MIDI"), "LOOP normal: sin selector (un loop no lleva notas)");

    settings.setValue ("noteInfo", infoBefore);
    settings.saveIfNeeded();
    return failures == 0 ? 0 : 1;
}

// 16-12-2026: the Nueva (the redesign's test, phase P1): it opens, it goes back and forth with the Clásica keeping the
// state, its tabs' switches are the Clásica's parameters, MASTER opens over the page, and pictures at 60, 100 and 200 %.
// 16-12-2026: every text drawn while the probe is on (the test build's JUCE calls it): texts cut, squeezed under 90 %,
// or under 9.5 px on the screen, by the picture they were in (the user: at 60 % none under 9.5 px; then the smallest
// size became 80 %). 9.2 px: a text drawn into a kept image (StillLayer) measures its image's rounded scale, not the screen's.
namespace juce { extern void (*reanimaTextProbe) (const String&, const Font&, Rectangle<float>, int, float, bool, float); }
static juce::String probeShot;
static std::map<juce::String, juce::String> probeFound;     // text + problem -> first picture
static void textProbe (const juce::String& text, const juce::Font& f, juce::Rectangle<float> area, int maxLines, float minScale,
                       bool fitted, float pixelScale)
{
    const auto shown = text.trim();
    if (shown.length() < 2 || area.getWidth() < 1.0f)      // (single arrows and marks: their glyph's room is the button)
        return;
    float w = 0.0f;
    for (const auto& line : juce::StringArray::fromLines (shown))
        w = std::max (w, juce::GlyphArrangement::getStringWidth (f, line));
    const float px = f.getHeight() * pixelScale;
    juce::String why;
    if (px < 9.2f)
        why << "pequeño " << juce::String (px, 1) << " px";
    else if (w > area.getWidth() + 0.5f && ! shown.containsAnyOf ("\r\n"))
    {
        if (! fitted)
            why << "cortado (" << juce::roundToInt (w) << ">" << juce::roundToInt (area.getWidth()) << ")";
        else if (maxLines <= 1 || (shown.length() <= 12 && ! shown.containsAnyOf (" -\t")))     // (JUCE never wraps a short word)
        {
            const float squeeze = area.getWidth() / w;
            if (squeeze < minScale)
                why << "cortado (" << juce::roundToInt (w) << ">" << juce::roundToInt (area.getWidth()) << ")";
            else if (squeeze < 0.9f)
                why << "comprimido " << juce::roundToInt (squeeze * 100.0f) << " %";
        }
        else if (w * (minScale > 0.0f ? minScale : 0.7f) < area.getWidth())     // (JUCE squeezes before it wraps)
        {
            const float squeeze = area.getWidth() / w;
            if (squeeze < 0.9f)
                why << "comprimido " << juce::roundToInt (squeeze * 100.0f) << " %";
        }
        else
        {
            const int lines = (int) std::ceil (w / area.getWidth() * 1.08f);
            const float h = std::min (f.getHeight(), area.getHeight() / (float) lines);
            if (lines > maxLines)
                why << "no cabe en " << maxLines << " líneas";
            else if (h * pixelScale < 9.4f)
                why << "en " << lines << " líneas a " << juce::String (h * pixelScale, 1) << " px";
        }
    }
    if (why.isNotEmpty())
    {
        const auto key = shown.substring (0, 40) + "  ->  " + why;
        if (probeFound.find (key) == probeFound.end())
            probeFound[key] = probeShot;
    }
}

int checkNueva (const juce::File& out, const juce::File& sampleFile)
{
    ReanimaEditor::offerWelcome = false;
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    waitFor ([&p] { p.serviceMessageThread(); return ! p.isLoading() && p.getSample() != nullptr && p.getSample()->forAllEngines; }, 60000);
    p.serviceMessageThread();
    p.setFxSlotType (0, Fx::Distortion);
    p.setFxSlotType (1, Fx::Reverb);
    const auto set = [&p] (int index, float value)
    {
        if (auto* param = p.apvts.getParameter (P::defs()[(size_t) index].id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };
    set (P::FltOn, 1.0f);

    const auto opened = juce::Time::getMillisecondCounterHiRes();
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    const double openMs = juce::Time::getMillisecondCounterHiRes() - opened;
    auto* ed = dynamic_cast<ReanimaEditor*> (editor.get());
    if (ed == nullptr)
        return 1;
    editor->setVisible (true);
    ed->showChdPanel (false);
    check (ed->nuevaOpen() && ed->nuevaUi() != nullptr, "nueva: abre con la Nueva");
    auto& nu = *ed->nuevaUi();
    editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
    wait (200);
    check (nu.isVisible() && nu.getWidth() == ReanimaEditor::nuevaW && nu.getHeight() == ReanimaEditor::nuevaH, "nueva: lienzo 1280 x 800",
           juce::String (nu.getWidth()) + " x " + juce::String (nu.getHeight()));
    std::printf ("abrir la ventana con la Nueva: %.0f ms\n", openMs);

    // the tabs' switches are the parameters of today's tabs
    const auto buttonFor = [&nu] (int index)
    {
        juce::Button* found = nullptr;
        std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getName() == P::u8 (P::defs()[(size_t) index].name) && found == nullptr)
                    found = b;
                visit (*child);
            }
        };
        visit (nu);
        return found;
    };
    for (const int power : { P::SecFilterMod, P::SecChdSeq, P::SecFx })
    {
        auto* b = buttonFor (power);
        set (power, 0.0f);
        wait (60);
        const bool off = b != nullptr && ! b->getToggleState();
        set (power, 1.0f);
        wait (60);
        const bool on = b != nullptr && b->getToggleState();
        check (b != nullptr && off && on, "nueva: interruptor de pestaña = " + P::u8 (P::defs()[(size_t) power].name));
    }
    for (int t = 0; t < NuevaUi::numPages; ++t)
        std::printf ("  pestaña %d: %s\n", t, nu.tabSummary (t).toRawUTF8());
    // 17-12-2026: the lines say only what is on (nothing when all is off), the effects by name
    {
        const float chd = p.paramValue (P::ChdOn), arp = p.paramValue (P::ArpOn), stepFx = p.paramValue (P::StepFxOn);
        set (P::ChdOn, 0.0f); set (P::ArpOn, 0.0f); set (P::StepFxOn, 0.0f);
        const auto genOff = nu.tabSummary (NuevaUi::Generador), fxNames = nu.tabSummary (NuevaUi::Efectos);
        set (P::ChdOn, 1.0f);
        const auto genChd = nu.tabSummary (NuevaUi::Generador);
        set (P::ArpOn, 1.0f);
        const auto genBoth = nu.tabSummary (NuevaUi::Generador);
        set (P::StepFxOn, 1.0f);
        const auto fxStep = nu.tabSummary (NuevaUi::Efectos);
        set (P::ChdOn, chd); set (P::ArpOn, arp); set (P::StepFxOn, stepFx);
        check (genOff.isEmpty() && genChd == "CHD" && genBoth.startsWith (P::u8 ("CHD · ")) && ! genBoth.containsIgnoreCase ("apagado"),
               "nueva: GENERADOR dice sólo lo encendido (nada con todo apagado)", "'" + genOff + "' / " + genChd + " / " + genBoth);
        check (fxNames.isNotEmpty() && ! fxNames.contains ("efecto") && ! fxNames.contains ("STEP FX") && fxStep.contains ("STEP FX"),
               "nueva: FX nombra sus efectos, y STEP FX sólo encendido", fxNames + " / " + fxStep);
        for (const auto& line : { genOff, genChd, genBoth, fxNames, fxStep, nu.tabSummary (NuevaUi::Movimiento) })
            check (! line.containsIgnoreCase ("apagado"), "nueva: ninguna línea de pestaña dice «apagado»", line);
    }

    // P2 · SONIDO: SAMPLE's and EDICIÓN's panels on the Nueva's page. 16-12-2026, the Clásica removed: every control the
    // editor builds is in the Nueva (none left behind on the pages that are never shown)
    const auto paramsIn = [] (juce::Component& root)
    {
        std::set<juce::String> ids;
        std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (child->getComponentID().startsWith ("p:"))
                    ids.insert (child->getComponentID());
                visit (*child);
            }
        };
        visit (root);
        return ids;
    };
    {
        const auto inNueva = paramsIn (nu), everywhere = paramsIn (*editor);
        juce::StringArray left;
        for (auto& id : everywhere)
            if (inNueva.count (id) == 0)
                left.add (P::u8 (P::defs()[(size_t) id.fromFirstOccurrenceOf ("p:", false, false).getIntValue()].name));
        check (inNueva.size() > 200 && left.isEmpty(), "nueva: todos los controles que construye el editor están en la Nueva",
               juce::String ((int) inNueva.size()) + " controles" + (left.isEmpty() ? juce::String() : ", fuera: " + left.joinIntoString (", ")));
        auto* tabsHidden = findChild<juce::TabbedComponent> (*editor);
        check (tabsHidden == nullptr || ! tabsHidden->isShowing(), "nueva: la interfaz de antes no se ve nunca");
    }
    auto* wave = findChild<WaveformView> (nu);
    check (wave != nullptr && wave->getParentComponent() == &nu.pageComponent (NuevaUi::Sonido) && wave->isVisible(), "nueva P2: la onda está en SONIDO");
    check (findChild<EditView> (nu.pageComponent (NuevaUi::Sonido)) != nullptr, "nueva P2: el editor del sample está en SONIDO");

    // P3 · MOVIMIENTO: FILTRO · MOD's and MATRIZ's controls there, the list of rows growing, a source dropped connecting
    {
        auto& motion = nu.pageComponent (NuevaUi::Movimiento);
        const auto motionIds = paramsIn (motion);
        int rowsHere = 0;
        std::function<void (juce::Component&)> count = [&] (juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                rowsHere += child->getComponentID().startsWith ("mrow:") ? 1 : 0;
                count (*child);
            }
        };
        count (motion);
        check (motionIds.size() > 40 && rowsHere == 16, "nueva P3: MOVIMIENTO tiene los controles del filtro, la modulación y las 16 filas de la MATRIZ",
               juce::String ((int) motionIds.size()) + " controles, " + juce::String (rowsHere) + " filas");
        nu.setPage (NuevaUi::Movimiento);
        wait (100);
        const int before = nu.matrixRowsShown();
        for (const auto [src, param] : { std::pair { (int) P::SrcLfo1, (int) P::FltFreq }, { (int) P::SrcEnv2, (int) P::FltDrive }, { (int) P::SrcMacro2, (int) P::FltRes } })
        {
            int slot = -1;
            const auto made = p.connectModulation (src, SynthEngine::destOf (param), slot);
            check (made == ReanimaProcessor::Connect::Created, "nueva P3: conexión creada en la fila " + juce::String (slot + 1));
        }
        wait (150);
        check (before == 1 && nu.matrixRowsShown() == 4, "nueva P3: la matriz crece con las conexiones (una libre siempre)",
               juce::String (before) + " -> " + juce::String (nu.matrixRowsShown()));

        // 16-12-2026: the LFOs in one block with tabs, SIDECHAIN in ⚙'s window, FILTRO's knobs on two lines. Every control
        // of the page can be reached (its tab chosen, the window opened) and sits inside the page.
        {
            std::function<juce::Component* (juce::Component&, const juce::String&)> byId = [&] (juce::Component& c, const juce::String& id) -> juce::Component*
            {
                if (c.getComponentID() == id)
                    return &c;
                for (auto* ch : c.getChildren())
                    if (auto* f = byId (*ch, id))
                        return f;
                return nullptr;
            };
            const auto shownIn = [&] (juce::Component* c)
            {
                for (auto* at = c; at != nullptr && at != &motion; at = at->getParentComponent())
                    if (! at->isVisible())
                        return false;
                return c != nullptr && ! c->getBounds().isEmpty()
                       && motion.getLocalBounds().contains (motion.getLocalArea (c, c->getLocalBounds()));
            };
            std::set<juce::String> reached;
            std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
            {
                for (auto* ch : c.getChildren())
                {
                    if (ch->getComponentID().startsWith ("p:") && shownIn (ch))
                        reached.insert (ch->getComponentID());
                    visit (*ch);
                }
            };
            bool tabsOk = true;
            for (int l = 0; l < 3; ++l)
            {
                nu.showLfo (l);
                wait (60);
                for (int k = 0; k < 3; ++k)
                    tabsOk = tabsOk && byId (motion, "s:LFO " + juce::String (k + 1)) != nullptr
                             && byId (motion, "s:LFO " + juce::String (k + 1))->isVisible() == (k == l);
                visit (motion);
            }
            check (tabsOk, "nueva P3: las pestañas LFO 1 · 2 · 3 muestran un LFO cada vez");
            // Armónico's own knobs (Realce, Región) show with that type
            {
                auto* type = p.apvts.getParameter (P::defs()[(size_t) P::FltType].id);
                const float was = type->getValue();
                type->setValueNotifyingHost (type->convertTo0to1 ((float) P::Harmonic));
                wait (300);
                ed->runLiveFrame();
                wait (100);
                visit (motion);
                type->setValueNotifyingHost (was);
                wait (300);
            }
            nu.showLfo (0);
            auto* side = byId (motion, "s:SIDECHAIN");
            const bool closedFirst = side != nullptr && ! side->isVisible();
            nu.showSidechain (true);
            wait (80);
            const bool opened = nu.sidechainOpen() && side != nullptr && shownIn (side);
            visit (motion);
            nu.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            wait (60);
            check (closedFirst && opened && ! nu.sidechainOpen(), "nueva P3: ⚙ abre la ventana de SIDECHAIN dentro de la página y Esc la cierra");
            juce::StringArray unreached;
            // (MATRIZ's rows: those in use and one free are shown, the test above)
            for (auto& id : motionIds)
                if (reached.count (id) == 0 && P::matrixRowOf (id.fromFirstOccurrenceOf ("p:", false, false).getIntValue()) < 0)
                    unreached.add (P::u8 (P::defs()[(size_t) id.fromFirstOccurrenceOf ("p:", false, false).getIntValue()].name));
            check (unreached.isEmpty(), "nueva P3: todos los mandos de MOVIMIENTO se alcanzan y caben en la página",
                   juce::String ((int) reached.size()) + " alcanzados" + (unreached.isEmpty() ? juce::String() : ", faltan: " + unreached.joinIntoString (", ")));
            auto* freq = byId (motion, "p:" + juce::String ((int) P::FltFreq));
            auto* env = byId (motion, "p:" + juce::String ((int) P::FltEnvAmt));
            auto* key = byId (motion, "p:" + juce::String ((int) P::FltKey));
            auto* fol = byId (motion, "p:" + juce::String ((int) P::FltFollow));
            const bool lines = freq != nullptr && env != nullptr && key != nullptr && fol != nullptr
                               && env->getY() == freq->getY() && key->getY() > freq->getBottom() && fol->getY() == key->getY()
                               && key->getHeight() < freq->getHeight();
            check (lines, "nueva P3: FILTRO con Env 2 en la fila principal y Keytrack y Follower debajo, más pequeños",
                   freq != nullptr && env != nullptr && key != nullptr ? freq->getBounds().toString() + " / " + env->getBounds().toString() + " / " + key->getBounds().toString() : "no están");
        }
        juce::AudioBuffer<float> mbuf (2, 512);
        for (int b = 0; b < 30; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 57, 0.8f), 0);
            p.processBlock (mbuf, midi);
        }
        ed->runLiveFrame();
        wait (150);
    }

    // P4 · GENERADOR: CHD · ARP · SEQ's four panels there
    {
        auto& gen = nu.pageComponent (NuevaUi::Generador);
        int panels = 0;
        for (auto* c : gen.getChildren())
            panels += dynamic_cast<Section*> (c) != nullptr && c->isVisible() ? 1 : 0;
        check (paramsIn (gen).size() > 20 && panels == 4, "nueva P4: GENERADOR tiene TONALIDAD, DETECCIÓN, CHD y el ARPEGIADOR · SECUENCIADOR",
               juce::String ((int) paramsIn (gen).size()) + " controles, " + juce::String (panels) + " paneles");
    }

    // P5 · FX: FX's and STEP FX's controls there, the editor open inside its slot, and back where they were
    {
        std::function<juce::Component* (juce::Component&, const juce::String&)> findId = [&] (juce::Component& c, const juce::String& id) -> juce::Component*
        {
            if (c.getComponentID() == id)
                return &c;
            for (auto* ch : c.getChildren())
                if (auto* f = findId (*ch, id))
                    return f;
            return nullptr;
        };
        auto& fxNueva = nu.pageComponent (NuevaUi::Efectos);
        auto& fxPageNow = *findChild<FxPage> (fxNueva);
        check (paramsIn (fxNueva).size() > 10 && findId (fxNueva, "stepfx-grid") != nullptr && findId (fxNueva, "fxslot:0") != nullptr,
               "nueva P5: FX tiene las cadenas y STEP FX", juce::String ((int) paramsIn (fxNueva).size()) + " controles");
        // an effect in MAIN's first slot: its editor opens inside the slot
        p.setFxSlotType (0, 1);
        nu.setPage (NuevaUi::Efectos);
        if (auto* strip = findId (fxNueva, "fxslot:0"))
            strip->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                strip, strip, juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 1, false));
        wait (300);
        auto* editorBox = findId (fxNueva, "fx-editor");
        auto* slot0 = findId (fxNueva, "fxslot:0");
        const bool inside = editorBox != nullptr && slot0 != nullptr && editorBox->isVisible()
                            && slot0->getScreenBounds().contains (editorBox->getScreenBounds());
        check (inside, "nueva P5: el editor del efecto se abre dentro de su ranura",
               editorBox != nullptr && slot0 != nullptr ? editorBox->getScreenBounds().toString() + " en " + slot0->getScreenBounds().toString() : "no está");
        // the hidden tabs (where the panels were built) lay out their pages (a new window, a resize, a preset): FX stays
        // in the Nueva's place
        {
            const auto placed = fxPageNow.getBounds();
            if (auto* tabsHidden = findChild<juce::TabbedComponent> (*editor))
                tabsHidden->resized();
            fxPageNow.setTopLeftPosition (placed.getPosition() + juce::Point<int> (0, 18));
            wait (100);
            const bool stays = fxPageNow.getBounds() == placed && editorBox != nullptr && slot0 != nullptr
                               && slot0->getScreenBounds().contains (editorBox->getScreenBounds());
            check (stays, "nueva P5: FX no se descoloca cuando las páginas ocultas se recolocan",
                   fxPageNow.getBounds().toString() + " (debía " + placed.toString() + ")");
        }
    }

    // P6 · the welcome tour (the Nueva's): every step on something seen, inside the window, its bubble whole
    {
        ed->startWelcome();
        auto& g = ed->getGuide();
        wait (100);
        juce::StringArray bad;
        for (int i = 0; i < g.stepCount(); ++i)
        {
            g.showStep (i);
            wait (60);
            const auto t = g.targetArea();
            const bool needsTarget = g.stepAt (i).target != nullptr;
            if ((needsTarget && (t.isEmpty() || ! nu.getLocalBounds().contains (t))) || ! g.bubbleWhole())
                bad.add (g.stepAt (i).title + " " + t.toString());
        }
        check (g.isRunning() && g.stepCount() >= 14 && bad.isEmpty(), "nueva P6: el tour de bienvenida señala cada sitio y su texto cabe",
               juce::String (g.stepCount()) + " pasos" + (bad.isEmpty() ? juce::String() : ", mal: " + bad.joinIntoString (" | ")));
        g.stop();
        nu.setPage (NuevaUi::Sonido);
        wait (100);
    }

    // 16-12-2026: the quick guide and the guide of each page (the Nueva's): every step on something seen, inside the
    // window, its bubble whole; each page's guide shows its page and what the step opens (Editar, an LFO, SIDECHAIN, MASTER)
    {
        auto& g = ed->getGuide();
        const auto window = [&] { return juce::Rectangle<int> (0, 0, ReanimaEditor::nuevaW, ed->designHeight()); };
        const auto checkTour = [&] (const juce::String& name, int minSteps)
        {
            juce::StringArray bad;
            for (int i = 0; i < g.stepCount(); ++i)
            {
                g.showStep (i);
                wait (60);
                const auto t = g.targetArea();
                const bool needsTarget = g.stepAt (i).target != nullptr;
                if ((needsTarget && (t.isEmpty() || ! window().contains (t))) || ! g.bubbleWhole())
                    bad.add (g.stepAt (i).title + " " + t.toString());
            }
            check (g.isRunning() && g.stepCount() >= minSteps && bad.isEmpty(), "nueva: " + name + " señala cada sitio y su texto cabe",
                   juce::String (g.stepCount()) + " pasos" + (bad.isEmpty() ? juce::String() : ", mal: " + bad.joinIntoString (" | ")));
            g.stop();
        };
        ed->startQuickGuide();
        checkTour (P::u8 ("la Guía rápida"), 12);
        for (int pg = 0; pg < TabGuides::numPages; ++pg)
        {
            ed->startTabGuide (pg);
            checkTour ("la guía de " + TabGuides::tabName (pg), 6);
        }
        // the views: EDICIÓN's steps open Editar, the LFO's its tab, SIDECHAIN and MASTER their windows; the next step closes them
        bool views = true;
        juce::String viewsWhy;
        const auto stepTitled = [&] (const char* title)
        {
            for (int i = 0; i < g.stepCount(); ++i)
                if (g.stepAt (i).title == P::u8 (title))
                    return i;
            return -1;
        };
        ed->startTabGuide (TabGuides::PageSonido);
        const int editStep = stepTitled ("El editor del sample"), firstStep = 0;
        g.showStep (editStep);
        wait (60);
        views = views && editStep >= 0 && nu.editing() && nu.currentPage() == NuevaUi::Sonido;
        g.showStep (firstStep);
        wait (60);
        views = views && ! nu.editing();
        viewsWhy << "editar " << (views ? "ok " : "MAL ");
        ed->startTabGuide (TabGuides::PageMovimiento);
        const int sideStep = stepTitled ("Sidechain");
        g.showStep (sideStep);
        wait (60);
        views = views && sideStep >= 0 && nu.sidechainOpen();
        g.showStep (0);
        wait (60);
        views = views && ! nu.sidechainOpen();
        viewsWhy << "sidechain " << (views ? "ok " : "MAL ");
        ed->startTabGuide (TabGuides::PageSalida);
        const int masterStep = stepTitled ("MASTER");
        g.showStep (masterStep);
        wait (60);
        views = views && masterStep >= 0 && nu.masterOpen();
        g.showStep (0);
        wait (60);
        views = views && ! nu.masterOpen();
        viewsWhy << "master " << (views ? "ok" : "MAL");
        g.stop();
        check (views, P::u8 ("nueva: las guías abren lo que explican (Editar, SIDECHAIN, MASTER) y lo cierran al seguir"), viewsWhy);
        nu.setPage (NuevaUi::Sonido);
        wait (100);
    }

    // P6 · texts on one line: no label of the Nueva cut (each page, at 100 %)
    {
        juce::StringArray cut;
        int seen = 0;
        const auto sizeBefore = ed->getBounds();
        for (const float scale : { 0.8f, 1.0f, 2.0f })
        for (int pg = 0; pg < NuevaUi::numPages; ++pg)
        {
            if (pg == 0)
            {
                ed->setSize (juce::roundToInt (ReanimaEditor::nuevaW * scale), juce::roundToInt (ReanimaEditor::nuevaH * scale));
                wait (150);
            }
            nu.setPage (pg);
            wait (120);
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                for (auto* ch : c.getChildren())
                {
                    if (! ch->isVisible())
                        continue;
                    if (auto* l = dynamic_cast<juce::Label*> (ch); l != nullptr && l->getText().isNotEmpty() && ! l->isBeingEdited())
                    {
                        ++seen;
                        const auto f = l->getFont();
                        const auto border = l->getBorderSize();
                        const float room = (float) (l->getWidth() - border.getLeftAndRight());
                        const float need = juce::GlyphArrangement::getStringWidth (f, l->getText()) * l->getMinimumHorizontalScale();
                        const int lines = juce::jmax (1, (int) ((l->getHeight() - border.getTopAndBottom()) / juce::jmax (1.0f, f.getHeight())));
                        if (need > room * (float) lines + 1.0f && room > 0.0f)
                            cut.add (juce::String (juce::roundToInt (scale * 100.0f)) + "%/" + juce::String (pg) + ":" + l->getText().substring (0, 24) + " (" + juce::String ((int) need) + ">" + juce::String ((int) room) + ")");
                    }
                    walk (*ch);
                }
            };
            walk (nu);
        }
        ed->setSize (sizeBefore.getWidth(), sizeBefore.getHeight());
        wait (150);
        check (cut.isEmpty(), "nueva P6: ningún texto cortado en las cuatro páginas (80, 100 y 200 %)", juce::String (seen) + " textos, " + juce::String (cut.size()) + " cortados" + (cut.isEmpty() ? juce::String() : ": " + cut.joinIntoString (" | ")));
        nu.setPage (NuevaUi::Sonido);
        wait (100);
    }

    // P6 · every button and menu of the Nueva says what it does (its tooltip, or its parent's)
    {
        juce::StringArray mute;
        for (int pg = 0; pg < NuevaUi::numPages; ++pg)
        {
            nu.setPage (pg);
            wait (80);
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                for (auto* ch : c.getChildren())
                {
                    if (! ch->isVisible())
                        continue;
                    const bool control = dynamic_cast<juce::Button*> (ch) != nullptr || dynamic_cast<juce::ComboBox*> (ch) != nullptr;
                    if (control && dynamic_cast<juce::ScrollBar*> (ch->getParentComponent()) == nullptr)
                    {
                        juce::String tip;
                        for (auto* p = ch; p != nullptr && tip.isEmpty(); p = p->getParentComponent())
                            if (auto* client = dynamic_cast<juce::TooltipClient*> (p))
                                tip = client->getTooltip();
                        if (tip.isEmpty())
                        {
                            juce::String name = ch->getName();
                            if (auto* b = dynamic_cast<juce::Button*> (ch); b != nullptr && b->getButtonText().isNotEmpty())
                                name = b->getButtonText();
                            if (auto* box = dynamic_cast<juce::ComboBox*> (ch))
                                name = "menu " + box->getText();
                            name << " [" << ch->getComponentID() << " / " << ch->getParentComponent()->getComponentID() << "]";
                            mute.addIfNotAlreadyThere (name);
                        }
                    }
                    walk (*ch);
                }
            };
            walk (nu);
        }
        check (mute.isEmpty(), "nueva P6: todos los botones y menús tienen su ayuda emergente",
               juce::String (mute.size()) + (mute.isEmpty() ? juce::String() : ": " + mute.joinIntoString (" | ")));
        nu.setPage (NuevaUi::Sonido);
        wait (100);
    }

    // MASTER over the page, closed by Esc
    nu.showMaster (true);
    wait (60);
    const bool openNow = nu.masterOpen();
    nu.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
    check (openNow && ! nu.masterOpen(), "nueva: MASTER se abre y Esc lo cierra");

    // pictures: each page at 60, 100 and 200 %, MASTER open, the keyboard under it
    juce::AudioBuffer<float> buf (2, 512);
    for (int b = 0; b < 40; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 57, 0.8f), 0);
        p.processBlock (buf, midi);
    }
    const auto shoot = [&] (const juce::String& name)
    {
        wait (120);
        const auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        auto file = out.getChildFile (name + ".png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (img, stream);
    };
    const char* names[] = { "sonido", "movimiento", "generador", "fx" };
    for (const float scale : { 0.8f, 1.0f, 2.0f })
    {
        editor->setSize (juce::roundToInt (ReanimaEditor::nuevaW * scale), juce::roundToInt (ReanimaEditor::nuevaH * scale));
        const auto tag = juce::String (juce::roundToInt (scale * 100.0f));
        for (int t = 0; t < NuevaUi::numPages; ++t)
        {
            nu.setPage (t);
            if (scale == 1.0f || t <= 3)
                shoot ("nueva_" + juce::String (t + 1) + "_" + names[t] + "_" + tag);
        }
        nu.setPage (0);
        nu.showMaster (true);
        shoot ("nueva_master_" + tag);
        nu.showMaster (false);
    }
    editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
    // MOVIMIENTO: another LFO's tab, and SIDECHAIN's window
    nu.setPage (NuevaUi::Movimiento);
    nu.showLfo (1);
    shoot ("nueva_2_movimiento_lfo2");
    nu.showLfo (0);
    nu.showSidechain (true);
    shoot ("nueva_2_movimiento_sidechain");
    nu.showSidechain (false);
    // SONIDO with each engine, LOOP and Slice, and Editar
    nu.setPage (NuevaUi::Sonido);
    const char* engineNames[] = { "A", "B", "C", "D", "E", "F" };
    for (int e = 0; e < 6; ++e)
    {
        set (P::Engine, (float) e);
        wait (120);
        shoot (juce::String ("nueva_sonido_motor_") + engineNames[e]);
    }
    // the most crowded editors: EQ (10 controls) and Reverb in BUS 1, the editor open in its slot
    for (const auto [type, name] : { std::pair { (int) Fx::EQ, "eq" }, { (int) Fx::Reverb, "reverb" }, { (int) Fx::Impronta, "impronta" } })
    {
        nu.setPage (NuevaUi::Efectos);
        std::function<juce::Component* (juce::Component&)> slotOf = [&] (juce::Component& c) -> juce::Component*
        {
            if (c.getComponentID() == "fxslot:" + juce::String (P::fxMainSlots))
                return &c;
            for (auto* ch : c.getChildren())
                if (auto* f = slotOf (*ch))
                    return f;
            return nullptr;
        };
        // chosen in the slot's menu, as by hand (that selects the slot)
        if (auto* strip = slotOf (nu.pageComponent (NuevaUi::Efectos)))
            if (auto* menu = findChild<juce::ComboBox> (*strip))
                menu->setSelectedItemIndex (type, juce::sendNotificationSync);
        wait (300);
        shoot (juce::String ("nueva_4_fx_bus1_") + name + "_100");
    }
    p.setFxSlotType (P::fxMainSlots, Fx::Empty);
    wait (200);
    {
        std::function<juce::Component* (juce::Component&)> firstSlot = [&] (juce::Component& c) -> juce::Component*
        {
            if (c.getComponentID() == "fxslot:0")
                return &c;
            for (auto* ch : c.getChildren())
                if (auto* f = firstSlot (*ch))
                    return f;
            return nullptr;
        };
        if (auto* strip = firstSlot (nu.pageComponent (NuevaUi::Efectos)))
            strip->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                strip, strip, juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 1, false));
        wait (200);
    }

    // the welcome tour, a few of its steps
    ed->startWelcome();
    for (int i = 0; i < ed->getGuide().stepCount(); ++i)
    {
        const auto title = ed->getGuide().stepAt (i).title;
        if (title == "Bienvenido a Reanima" || title == "Editar" || title == "MATRIZ" || title == "STEP FX" || title == "SALIDA")
        {
            ed->getGuide().showStep (i);
            wait (150);
            shoot ("nueva_tour_" + juce::String (i + 1).paddedLeft ('0', 2) + "_" + title.toLowerCase().replaceCharacter (' ', '_'));
        }
    }
    ed->getGuide().stop();
    wait (100);

    set (P::ChdOn, 1.0f);
    set (P::ArpOn, 1.0f);
    nu.setPage (NuevaUi::Generador);
    shoot ("nueva_3_generador_chd_arp_100");
    set (P::ChdOn, 0.0f);
    set (P::ArpOn, 0.0f);
    nu.setPage (NuevaUi::Sonido);
    set (P::Engine, 0.0f);
    set (P::PlayMode, (float) P::PlayLoop);
    set (P::LoopKind, (float) P::LoopNormal);
    wait (300);
    shoot ("nueva_sonido_loop");
    set (P::LoopKind, (float) P::LoopSlice);
    wait (600);
    shoot ("nueva_sonido_slice");
    nu.setEditing (true);
    shoot ("nueva_sonido_editar_slice");
    set (P::PlayMode, (float) P::PlayOneShot);
    wait (200);
    shoot ("nueva_sonido_editar");
    check (nu.editing() && findChild<EditView> (*editor) != nullptr && findChild<EditView> (*editor)->isVisible(), "nueva P2: Editar muestra el editor del sample");
    nu.setEditing (false);
    wait (100);
    check (wave != nullptr && wave->isVisible() && findChild<EditView> (*editor) != nullptr && ! findChild<EditView> (*editor)->isVisible(), "nueva P2: y otro clic vuelve a la onda");
    for (const float scale : { 0.8f, 2.0f })
    {
        editor->setSize (juce::roundToInt (ReanimaEditor::nuevaW * scale), juce::roundToInt (ReanimaEditor::nuevaH * scale));
        shoot ("nueva_sonido_" + juce::String (juce::roundToInt (scale * 100.0f)));
        nu.setEditing (true);
        shoot ("nueva_sonido_editar_" + juce::String (juce::roundToInt (scale * 100.0f)));
        nu.setEditing (false);
    }
    editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
    set (P::SecFx, 0.0f);
    nu.setPage (NuevaUi::Efectos);
    shoot ("nueva_4_fx_apagado_100");
    set (P::SecFx, 1.0f);
    ed->showChdPanel (true);
    wait (100);
    check (ed->getHeight() == ReanimaEditor::nuevaH + ReanimaEditor::chdPanelHeight, "nueva: el teclado crece la ventana por debajo",
           juce::String (ed->getHeight()));
    shoot ("nueva_teclado_100");
    // 16-12-2026: everything at the smallest size, 80 %, where the smallest texts suffer (texto_*_80); the probe lists
    // every text cut, squeezed or under 9.5 px
    {
        juce::String shotTag;
        const auto shoot = [&] (const juce::String& name)
        {
            probeShot = name + shotTag;
            wait (120);
            juce::reanimaTextProbe = textProbe;         // only the picture's own painting, not the repaints while it settles
            const auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            juce::reanimaTextProbe = nullptr;
            auto file = out.getChildFile (name + shotTag + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat().writeImageToStream (img, stream);
        };
        // at 100 % first (what is already tight there, the user left as it is), then at 80 %: only what 80 % breaks fails
        std::map<juce::String, juce::String> atFull;
        for (const float probeScale : { 1.0f, 0.8f })
        {
        probeFound.clear();
        shotTag = "_" + juce::String (juce::roundToInt (probeScale * 100.0f));
        ed->showChdPanel (false);
        wait (150);
        editor->setSize (juce::roundToInt (ReanimaEditor::nuevaW * probeScale), juce::roundToInt (ReanimaEditor::nuevaH * probeScale));
        for (int t = 0; t < NuevaUi::numPages; ++t)
        {
            nu.setPage (t);
            shoot ("texto_nueva_pagina_" + juce::String (t + 1));
        }
        nu.setPage (0);
        nu.showMaster (true);
        shoot ("texto_nueva_master");
        nu.showMaster (false);
        nu.setEditing (true);
        shoot ("texto_nueva_sonido_editar");
        nu.setEditing (false);
        nu.setPage (NuevaUi::Movimiento);
        nu.showLfo (1);
        shoot ("texto_nueva_movimiento_lfo2");
        nu.showLfo (0);
        nu.showSidechain (true);
        shoot ("texto_nueva_movimiento_sidechain");
        nu.showSidechain (false);
        nu.setPage (NuevaUi::Sonido);
        for (int e = 0; e < 6; ++e)
        {
            set (P::Engine, (float) e);
            wait (120);
            shoot (juce::String ("texto_nueva_sonido_motor_") + engineNames[e]);
        }
        set (P::Engine, 0.0f);
        set (P::ChdOn, 1.0f);
        set (P::ArpOn, 1.0f);
        nu.setPage (NuevaUi::Generador);
        shoot ("texto_nueva_generador_chd_arp");
        set (P::ChdOn, 0.0f);
        set (P::ArpOn, 0.0f);
        nu.setPage (NuevaUi::Sonido);
        set (P::PlayMode, (float) P::PlayLoop);
        set (P::LoopKind, (float) P::LoopSlice);
        wait (600);
        shoot ("texto_nueva_sonido_slice");
        nu.setEditing (true);
        shoot ("texto_nueva_sonido_editar_slice");
        nu.setEditing (false);
        // 17-12-2026: the longest choices of the row (Rejilla, 1 compás) and LOOP Normal's own row
        set (P::SliceBy, (float) P::SliceGrid);
        set (P::SliceDivision, 0.0f);
        wait (300);
        shoot ("texto_nueva_sonido_slice_compas");
        set (P::SliceBy, 0.0f);
        set (P::SliceDivision, 3.0f);
        set (P::LoopKind, 0.0f);
        wait (300);
        shoot ("texto_nueva_sonido_loop");
        set (P::PlayMode, (float) P::PlayOneShot);
        p.setFxSlotType (0, Fx::EQ);
        nu.setPage (NuevaUi::Efectos);
        wait (300);
        shoot ("texto_nueva_fx_eq");
        ed->showChdPanel (true);
        wait (150);
        shoot ("texto_nueva_teclado");
        ed->showChdPanel (false);
        // every guide's step on screen (the page and view it opens, its bubble)
        for (int g = 0; g < TabGuides::numPages; ++g)
        {
            ed->startTabGuide (g);
            for (int i = 0; i < ed->getGuide().stepCount(); i += 3)
            {
                ed->getGuide().showStep (i);
                shoot ("texto_guia_" + juce::String (g + 1) + "_" + juce::String (i + 1).paddedLeft ('0', 2));
            }
            ed->getGuide().stop();
        }
        nu.setPage (NuevaUi::Sonido);
        nu.setEditing (false);
        juce::reanimaTextProbe = nullptr;
        if (probeScale == 1.0f)
        {
            atFull = probeFound;
            std::printf ("\n   textos ya justos al 100 %%: %d\n", (int) atFull.size());
            for (const auto& [what, where] : atFull)
                std::printf ("   [100] %s   (%s)\n", what.toRawUTF8(), where.toRawUTF8());
            continue;
        }
        juce::StringArray onlySmall;
        for (const auto& [what, where] : probeFound)
        {
            const auto textOnly = what.upToFirstOccurrenceOf ("  ->", false, false);
            bool alsoFull = false;
            for (const auto& [w100, s100] : atFull)
                alsoFull = alsoFull || w100.upToFirstOccurrenceOf ("  ->", false, false) == textOnly;
            if (! alsoFull)
                onlySmall.add (what + "   (" + where + ")");
        }
        std::printf ("\n   textos que el 80 %% estropea: %d\n", onlySmall.size());
        for (const auto& line : onlySmall)
            std::printf ("   [80] %s\n", line.toRawUTF8());
        check (onlySmall.isEmpty(), P::u8 ("al 80 %: ningún texto cortado, comprimido ni bajo 9,5 px (que al 100 % estuviera bien)"),
               juce::String (onlySmall.size()) + " textos");
        }
    }
    editor.reset();
    std::printf ("\n%s\n", failures == 0 ? "UI OK" : "UI CON FALLOS");
    return failures == 0 ? 0 : 1;
}

int main (int argc, char* argv[])
{
    ReanimaProcessor::masterLinkDefault = false;           // whatever Live is open on this computer
    ReanimaProcessor::loadKeyboardCalibration = false;     // the plugin as it is, whatever this computer's keyboard
    juce::ScopedJuceInitialiser_GUI init;
    // the dice deal from a deck kept in a file: the tests' own, not the user's (07-12-2026)
    Dice::setStoreFile (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_pruebas.dados"));
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    const juce::File out (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    out.createDirectory();
    // 13-12-2026: the browser's catalogue and the tag corrections of the tests go to a copy here: the user's are only read
    juce::SharedResourcePointer<Catalog::Catalogue> testCatalogue;
    juce::SharedResourcePointer<Tags::UserTags> testTags;
    {
        const auto real = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("BlackPanda/Reanima/Catalogo");
        const auto copy = out.getChildFile ("Catalogo_copia");
        copy.deleteRecursively();
        real.copyDirectoryTo (copy);
        testCatalogue->setCacheFolder (copy);
        out.getChildFile ("Etiquetas_prueba.xml").deleteFile();
        testTags->setFileForTests (out.getChildFile ("Etiquetas_prueba.xml"));
    }

    ReanimaProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    const auto userPresetFolder = proc.getPresetFolder();
    const auto librarySigBefore = live_checks::librarySignature (userPresetFolder);
    const auto sampleFile = writePluck (out);
    std::printf ("load: %s\n", proc.loadSampleNow (sampleFile) ? "ok" : "FAILED");

    if (argc > 2 && juce::String (argv[2]) == "automatizacion")
        return sweepAutomation (proc);
    if (argc > 2 && juce::String (argv[2]) == "nuevacontroles")
        return sweepNueva (proc);
    if (argc > 2 && juce::String (argv[2]) == "clip")
        return checkLiveClip (sampleFile, out);
    if (argc > 2 && juce::String (argv[2]) == "cargas")     // what is loaded by the user, on its own
    {
        checkFreshSample (sampleFile, out);
        checkDrop (sampleFile, out.getChildFile ("arrastre"));
        checkLoopMode (out.getChildFile ("loop"));
        return failures == 0 ? 0 : 1;
    }
    if (argc > 2 && juce::String (argv[2]) == "historial")
        return sweepHistory (proc, out);
    if (argc > 2 && juce::String (argv[2]) == "fase2")
        return checkPhase2 (proc, out);
    if (argc > 2 && juce::String (argv[2]) == "trozo")
        return checkSliceShotUi (out);
    if (argc > 2 && juce::String (argv[2]) == "chdpanel")
        return checkChdPanel (sampleFile, out);
    if (argc > 2 && juce::String (argv[2]) == "glifo")
    {
        for (const char* text : { "^", "\xe2\x86\x91", "\xe2\x96\xb8 a", "\xe2\x98\x85 a", "\xc2\xb7", "\xe2\x86\x92" })
            for (const bool bold : { false, true })
                for (const float w : { 200.0f, 20.0f })
                {
                    std::printf ("[%s] bold %d ancho %.0f... ", juce::String::fromUTF8 (text).toRawUTF8(), (int) bold, w);
                    const double t0 = juce::Time::getMillisecondCounterHiRes();
                    juce::GlyphArrangement ga;
                    ga.addFittedText (Theme::font (13.0f, bold), juce::String::fromUTF8 (text), 0, 0, w, 20, juce::Justification::centred, 2);
                    std::printf ("%d glifos, %.1f ms\n", ga.getNumGlyphs(), juce::Time::getMillisecondCounterHiRes() - t0);
                }
        return 0;
    }

    // explorador: the folder icon opens the sample browser in a real window (this computer's Live folders), many
    // times, with clicks on its rows (the preview) while notes play: how long the message thread is held at most.
    if (argc > 2 && juce::String (argv[2]) == "explorador")
    {
       #if JUCE_WINDOWS
        SetUnhandledExceptionFilter (printCrash);
        AddVectoredExceptionHandler (1, [] (EXCEPTION_POINTERS* i) -> LONG
        {
            if (i->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || i->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW)
                printCrash (i);
            return EXCEPTION_CONTINUE_SEARCH;
        });
       #endif
        ReanimaEditor::offerWelcome = false;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
        ed->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
        ed->setVisible (true);
        wait (500);
        juce::Button* folder = nullptr;
        std::function<void (juce::Component&)> find = [&] (juce::Component& c)
        {
            for (auto* ch : c.getChildren())
            {
                if (auto* b = dynamic_cast<juce::Button*> (ch); b != nullptr && b->getName() == "explorar")
                    folder = b;
                find (*ch);
            }
        };
        find (*ed);
        check (folder != nullptr, "explorador: el icono de carpeta existe");
        if (folder == nullptr)
            return 1;
        // The audio thread runs as in a host, all along.
        std::atomic<bool> running { true };
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> b (2, 128);
            for (int k = 0; running.load(); ++k)
            {
                juce::MidiBuffer m;
                if (k % 200 == 0) m.addEvent (juce::MidiMessage::noteOn (1, 48 + (k / 200) % 24, 0.8f), 0);
                if (k % 200 == 150) m.addEvent (juce::MidiMessage::allNotesOff (1), 0);
                b.clear();
                proc.processBlock (b, m);
                std::this_thread::sleep_for (std::chrono::microseconds (2600));
            }
        });
        // How long the message thread goes without running a 5 ms timer.
        struct Gap : juce::Timer
        {
            double last = juce::Time::getMillisecondCounterHiRes(), worst = 0.0;
            void timerCallback() override { const double now = juce::Time::getMillisecondCounterHiRes(); worst = std::max (worst, now - last); last = now; }
        } gap;
        gap.startTimer (5);
       #if JUCE_WINDOWS
        // A watchdog: if the message thread stops for 4 s, its stack (symbols from the .pdb, when there is one).
        HANDLE mainThread = nullptr;
        DuplicateHandle (GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
        std::thread watchdog ([&]
        {
            int dumps = 0;
            if (std::getenv ("SIN_PERRO") != nullptr) return;
            SymSetOptions (SYMOPT_UNDNAME | SYMOPT_LOAD_LINES);
            SymInitialize (GetCurrentProcess(), nullptr, TRUE);
            std::fprintf (stderr, "watchdog listo%c", 10);
            while (running.load() && dumps < 3)
            {
                std::this_thread::sleep_for (std::chrono::milliseconds (500));
                if (juce::Time::getMillisecondCounterHiRes() - gap.last < 4000.0)
                    continue;
                ++dumps;
                std::fprintf (stderr, "parado: suspendiendo%c", 10);
                SuspendThread (mainThread);
                CONTEXT ctx {};
                ctx.ContextFlags = CONTEXT_FULL;
                GetThreadContext (mainThread, &ctx);
                STACKFRAME64 frame {};
                frame.AddrPC.Offset = ctx.Rip; frame.AddrPC.Mode = AddrModeFlat;
                frame.AddrFrame.Offset = ctx.Rbp; frame.AddrFrame.Mode = AddrModeFlat;
                frame.AddrStack.Offset = ctx.Rsp; frame.AddrStack.Mode = AddrModeFlat;
                std::printf ("\n=== HILO DE MENSAJES PARADO (%d) ===\n", dumps);
                for (int k = 0; k < 60 && StackWalk64 (IMAGE_FILE_MACHINE_AMD64, GetCurrentProcess(), mainThread, &frame, &ctx, nullptr,
                                                       SymFunctionTableAccess64, SymGetModuleBase64, nullptr); ++k)
                {
                    alignas (SYMBOL_INFO) char buf[sizeof (SYMBOL_INFO) + 512] {};
                    auto* sym = reinterpret_cast<SYMBOL_INFO*> (buf);
                    sym->SizeOfStruct = sizeof (SYMBOL_INFO);
                    sym->MaxNameLen = 511;
                    DWORD64 disp = 0;
                    IMAGEHLP_LINE64 line {}; line.SizeOfStruct = sizeof (line); DWORD ld = 0;
                    const bool named = SymFromAddr (GetCurrentProcess(), frame.AddrPC.Offset, &disp, sym);
                    const bool lined = SymGetLineFromAddr64 (GetCurrentProcess(), frame.AddrPC.Offset, &ld, &line);
                    std::printf ("  %s  %s:%lu\n", named ? sym->Name : "?", lined ? line.FileName : "", lined ? line.LineNumber : 0ul);
                }
                ResumeThread (mainThread);
                std::fflush (stdout);
            }
        });
       #endif
        double worstOpen = 0.0, worstRows = 0.0;
        for (int round = 0; round < 30; ++round)
        {
            std::printf ("ronda %d: abrir\n", round);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            folder->triggerClick();
            wait (1);
            worstOpen = std::max (worstOpen, juce::Time::getMillisecondCounterHiRes() - t0);
            wait (300);
            if (auto* sb = findChild<SampleBrowser> (*ed))
                for (int s = 0; s < (int) sb->sources.size() && s < 4; ++s)
                {
                    std::printf ("  fuente %d %s\n", s, sb->sources[(size_t) s].name.toRawUTF8());
                    sb->openSource (s);
                    wait (400);
                    juce::ListBox* list = nullptr;
                    for (auto* ch : sb->getChildren())
                        if (auto* l = dynamic_cast<juce::ListBox*> (ch); l != nullptr && l->getName() == "archivos")
                            list = l;
                    if (list != nullptr)
                        for (int r = 0; r < std::min (6, list->getListBoxModel()->getNumRows()); ++r)
                        {
                            const double t1 = juce::Time::getMillisecondCounterHiRes();
                            std::printf ("    fila %d\n", r);
                            list->selectRow (r);
                            worstRows = std::max (worstRows, juce::Time::getMillisecondCounterHiRes() - t1);
                            wait (60);
                        }
                }
            folder->triggerClick();
            wait (100);
        }
        // Big files (the largest audio under the folder given as the 4th argument): heard and loaded while notes play.
        double worstPreview = 0.0, worstLoadGap = 0.0;
        if (argc > 3)
        {
            std::vector<juce::File> big;
            for (const auto& entry : juce::RangedDirectoryIterator (juce::File (juce::String::fromUTF8 (argv[3])), true, "*.wav;*.aif;*.aiff;*.flac;*.mp3"))
                if (entry.getFileSize() > 20 * 1024 * 1024 && big.size() < 4)
                    big.push_back (entry.getFile());
            for (const auto& f : big)
            {
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                proc.previewFile (f);
                const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
                worstPreview = std::max (worstPreview, ms);
                std::printf ("escucha %s (%.0f MB): %.1f ms\n", f.getFileName().toRawUTF8(), f.getSize() / 1048576.0, ms);
                wait (300);
                proc.stopPreview();
                gap.worst = 0.0;
                proc.loadSample (f);
                for (int k = 0; k < 600 && proc.isLoading(); ++k)
                    wait (20);
                wait (200);
                worstLoadGap = std::max (worstLoadGap, gap.worst);
                std::printf ("carga %s: hilo de mensajes parado como mucho %.1f ms\n", f.getFileName().toRawUTF8(), gap.worst);
            }
        }
        running = false;
        audio.join();
       #if JUCE_WINDOWS
        watchdog.join();
       #endif
        std::printf ("abrir: peor %.1f ms; escuchar una fila: peor %.1f ms; hilo de mensajes parado como mucho %.1f ms\n", worstOpen, worstRows, gap.worst);
        check (gap.worst < 250.0, "explorador: el hilo de mensajes nunca se para un cuarto de segundo", juce::String (gap.worst, 1) + " ms");
        ed->removeFromDesktop();
        return failures == 0 ? 0 : 1;
    }

    // vivo: only the checks of 29-11 (FAVS and the live drawings).
    if (argc > 2 && juce::String (argv[2]) == "nueva")
        return checkNueva (out, argc > 3 ? juce::File (juce::String::fromUTF8 (argv[3])) : sampleFile);
    if (argc > 2 && juce::String (argv[2]) == "motores")
    {
        // each engine's panel: <folder>/motor_<A..F>.png (23-12-2026)
        ReanimaEditor::offerWelcome = false;
        ReanimaProcessor p;
        p.prepareToPlay (48000.0, 512);
        p.loadSampleNow (argc > 3 ? juce::File (juce::String::fromUTF8 (argv[3])) : sampleFile);
        waitFor ([&p] { p.serviceMessageThread(); return ! p.isLoading() && p.getSample() != nullptr && p.getSample()->forAllEngines; }, 60000);
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
        editor->setVisible (true);
        if (auto* r = dynamic_cast<ReanimaEditor*> (editor.get()))
            r->showChdPanel (false);
        editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
        for (int e = 0; e < 6; ++e)
        {
            auto* param = p.apvts.getParameter (P::defs()[P::Engine].id);
            param->setValueNotifyingHost (param->convertTo0to1 ((float) e));
            wait (500);
            const auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.5f);
            auto file = out.getChildFile ("motor_" + juce::String::charToString ((juce::juce_wchar) ('A' + e)) + ".png");
            file.deleteFile();
            juce::FileOutputStream os (file);
            juce::PNGImageFormat().writeImageToStream (img, os);
        }
        return 0;
    }
    if (argc > 2 && juce::String (argv[2]) == "manual")
        return shootManual (out, argc > 3 ? juce::File (juce::String::fromUTF8 (argv[3])) : sampleFile);

    if (argc > 2 && juce::String (argv[2]) == "vivo")
    {
        live_checks::checkPresetUsage (out);
        live_checks::checkPresetBarUse (sampleFile);
        live_checks::checkTelemetry (sampleFile);
        live_checks::checkClock();
        live_checks::checkDrawings (sampleFile, out);
        live_checks::checkNoInterference (sampleFile);
        std::printf ("\n%s\n", failures == 0 ? "UI OK" : "UI CON FALLOS");
        return failures == 0 ? 0 : 1;
    }

    // Play a note so the playhead shows, with the filter on and a few rack effects.
    if (auto* f = proc.apvts.getParameter ("fltOn"))
        f->setValueNotifyingHost (1.0f);
    proc.setFxSlotType (0, Fx::Distortion);
    proc.setFxSlotType (1, Fx::Reverb);
    proc.setFxSlotType (P::fxMainSlots, Fx::Delay);
    proc.setFxSlotType (P::fxMainSlots + P::fxBusSlots, Fx::SplitLMH);
    proc.moveFxSlot (1, 0, 0);   // reverb before distortion

    juce::AudioBuffer<float> buf (2, 512);
    for (int b = 0; b < 30; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 57, 1.0f), 0);
        proc.processBlock (buf, midi);
    }
    std::printf ("peak after 30 blocks: %.3f\n", buf.getMagnitude (0, 512));

    ReanimaEditor::offerWelcome = false;       // the tour is checked on its own (checkWelcome)
    checkWelcome();
    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
    editor->setVisible (true);

    auto* tabs = findChild<juce::TabbedComponent> (*editor);
    const char* names[] = { "1_sample", "2_edicion", "3_filtro_mod", "4_matriz", "5_arp_seq", "6_fx", "7_step_fx" };
    auto shot = [&] (const juce::String& name)
    {
        const auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        auto file = out.getChildFile (name + ".png");
        file.deleteFile();
        juce::FileOutputStream os (file);
        juce::PNGImageFormat().writeImageToStream (img, os);
    };

    wait (200);
    for (int t = 0; t < tabs->getNumTabs(); ++t)
    {
        showTab (tabs, t);
        wait (100);
        shot (names[t]);
        // 07-12-2026: every die on show takes the click itself (nothing over it)
        std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
        {
            if (auto* die = dynamic_cast<DiceButton*> (&c); die != nullptr && die->isShowing())
            {
                const auto at = editor->getLocalPoint (die, die->getLocalBounds().getCentre());
                auto* hit = editor->getComponentAt (at);
                const bool ok = hit == die || (hit != nullptr && die->isParentOf (hit));
                check (ok, (juce::String ("el dado de ") + names[t] + " recibe el clic").toRawUTF8(),
                       hit == nullptr ? juce::String ("nada") : juce::String (typeid (*hit).name()) + " " + hit->getBounds().toString()
                                                                  + " en " + juce::String (hit->getParentComponent() != nullptr ? typeid (*hit->getParentComponent()).name() : ""));
            }
            for (auto* child : c.getChildren())
                visit (*child);
        };
        visit (*editor);
    }
    // 29-11-2026: the keyboard calibration; 30-11-2026 opened from the ? menu (no icon on the tab row any more)
    {
        auto* reanima = dynamic_cast<ReanimaEditor*> (editor.get());
        check (reanima != nullptr, "el editor es el de Reanima");
        if (reanima != nullptr)
            reanima->showCalibration (true);
        wait (200);
        check (reanima != nullptr && reanima->calibrationShown(), "el calibrado del teclado se abre (menú ?)");
        shot ("9_calibrar_teclado");
        if (reanima != nullptr)
            reanima->showCalibration (false);
        wait (100);
        check (reanima != nullptr && ! reanima->calibrationShown(), "el calibrado del teclado se cierra");
    }
    // 29-11-2026: the logo with its halo, three times larger (as a window scaled up draws it)
    {
        const auto img = editor->createComponentSnapshot ({ 0, 0, 200, 56 }, true, 3.0f);
        auto file = out.getChildFile ("0_logo_x3.png");
        file.deleteFile();
        juce::FileOutputStream os (file);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }
    // 29-11-2026: a source of the matrix being dragged: the knobs it can move outlined (each ring on its knob)
    ModDrag::dragging = P::SrcLfo1;
    showTab (tabs, OldTab::TabFilter);
    editor->repaint();
    wait (100);
    shot ("3_filtro_mod_arrastrando");
    ModDrag::dragging = -1;
    editor->repaint();

    // cachelive: as in a host, a new process opens the editor and clicks the folder: how many files the catalogue
    // knows, every 250 ms, from its cache on this computer (the first open in Live once showed none).
    if (argc > 2 && juce::String (argv[2]) == "cachelive")
    {
        ReanimaEditor::offerWelcome = false;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
        ed->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
        ed->setVisible (true);
        wait (300);
        juce::Button* folderButton = nullptr;
        std::function<void (juce::Component&)> find = [&] (juce::Component& c)
        {
            for (auto* ch : c.getChildren())
            {
                if (auto* b = dynamic_cast<juce::Button*> (ch); b != nullptr && b->getName() == "explorar")
                    folderButton = b;
                find (*ch);
            }
        };
        find (*ed);
        if (folderButton == nullptr)
            return 1;
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        folderButton->triggerClick();
        for (int k = 0; k < 60; ++k)
        {
            wait (250);
            if (auto* sb = findChild<SampleBrowser> (*ed))
            {
                const auto libs = sb->catalogueForTests().libraries();
                juce::String states;
                for (const auto& l : libs)
                    states << l.name << "=" << l.files << "(" << (int) l.state << ") ";
                std::printf ("%6.0f ms: %d en el catalogo; %s\n", juce::Time::getMillisecondCounterHiRes() - t0,
                             sb->catalogueForTests().totalFiles(), states.toRawUTF8());
            }
        }
        return 0;
    }

    // etiquetas: the browser's tags and search (13-12-2026) over a copy of this computer's catalogue (the real one and
    // the user's tag corrections are never written): whole words only, tags in both languages, family from the tags,
    // corrections by right click, the tag bar; and pictures.
    if (argc > 2 && juce::String (argv[2]) == "etiquetas")
    {
        const auto copy = out.getChildFile ("Catalogo_copia");
        juce::SharedResourcePointer<Catalog::Catalogue> cat;
        juce::SharedResourcePointer<Tags::UserTags> user;
        for (const auto& f : copy.findChildFiles (juce::File::findFiles, false, "*.cat"))
        {
            juce::FileInputStream in (f);
            if (in.readString() != "RCAT") continue;
            in.readInt();
            const juce::File root (in.readString());
            if (root.isDirectory() && ! root.getFullPathName().containsIgnoreCase ("scratchpad"))
                cat->addLibrary (root, root.getFileName(), false);
        }
        for (int k = 0, last = -1; k < 200; ++k)
        {
            wait (100);
            const int n = cat->totalFiles();
            if (n > 0 && n == last) break;
            last = n;
        }
        std::printf ("catálogo copiado: %d archivos\n", cat->totalFiles());
        const auto run = [&] (const juce::String& text) { Catalog::Filter f; f.text = text; return cat->query (f, 20000); };
        const auto names = [] (const std::vector<Catalog::Entry>& r, int n)
        {
            juce::StringArray s;
            for (int i = 0; i < std::min (n, (int) r.size()); ++i) s.add (r[(size_t) i].name);
            return s.joinIntoString (" | ");
        };
        for (const auto* t : { "kick", "hat", "hi hat", "bass", "bajo", "snare", "caja", "piano", "vox chop", "house", "deep house", "sub", "zenhiser", "guitarra acustica", "pad oscuro" })
        {
            const auto r = run (juce::String::fromUTF8 (t));
            std::printf ("  «%s»: %d · %s\n", t, (int) r.size(), names (r, 3).toRawUTF8());
        }
        // whole words: no "what", "bachata" for hat; no "submerged" for sub
        {
            int bad = 0;
            for (const auto& e : run ("hat")) bad += e.name.containsIgnoreCase ("what") || e.name.containsIgnoreCase ("bachata") ? 1 : 0;
            check (bad == 0, "etiquetas: «hat» no encuentra palabras que solo la contienen (what, bachata)", juce::String (bad));
            int sub = 0;
            for (const auto& e : run ("sub")) sub += e.name.containsIgnoreCase ("submerged") || e.name.containsIgnoreCase ("subtle") ? 1 : 0;
            check (sub == 0, "etiquetas: «sub» no encuentra «submerged» ni «subtle»", juce::String (sub));
        }
        // a pack's name does not make its files a bass; the tag comes from the name or a category folder
        {
            int fromPack = 0;
            for (const auto& e : run ("bass"))
                fromPack += ! Tags::ofName (e.name).test ((size_t) Tags::find ("bass")) && ! Tags::ofName (e.name).test ((size_t) Tags::find ("808"))
                         && ! Tags::ofFolder (e.folder, false).test ((size_t) Tags::find ("bass")) && ! Tags::ofFolder (e.folder, false).test ((size_t) Tags::find ("808")) ? 1 : 0;
            check (fromPack == 0, "etiquetas: «bass» solo trae archivos cuyo nombre o carpeta de categoría lo dice", juce::String (fromPack));
            check (run ("bass").size() == run (juce::String::fromUTF8 ("bajo")).size(), "etiquetas: «bajo» y «bass» encuentran lo mismo");
            check (run ("snare").size() == run ("caja").size(), "etiquetas: «caja» y «snare» encuentran lo mismo");
            check (run ("hat").size() == run ("hi hat").size(), "etiquetas: «hat» y «hi hat» encuentran lo mismo");
        }
        // "Pop Amapiano" no longer makes a log drum a piano
        {
            Catalog::Filter f; f.instruments = 1u << Catalog::Piano;
            int amapiano = 0;
            for (const auto& e : cat->query (f, 20000)) amapiano += e.folder.containsIgnoreCase ("amapiano") && ! e.name.containsIgnoreCase ("piano") ? 1 : 0;
            check (amapiano == 0, "etiquetas: la familia Piano no incluye muestras de packs «Amapiano» sin piano en el nombre", juce::String (amapiano));
        }
        // the tags' words read in the name: camel case, digits, two words, two known words together
        {
            const auto has = [] (const char* name, const char* tag) { return Tags::ofName (juce::String::fromUTF8 (name)).test ((size_t) Tags::find (tag)); };
            check (has ("110_Bm_KlessPad_01_TL", "pad"), "etiquetas: «KlessPad» lleva pad");
            check (has ("ff_btr_130_fx_loop_voximpact", "impact") && has ("ff_btr_130_fx_loop_voximpact", "vocals"), "etiquetas: «voximpact» lleva vocals e impact");
            check (has ("DS_SG2_drum_hat_open_classic", "hihat"), "etiquetas: «hat» lleva hihat");
            check (has ("dfg2_gtr120_hoxtonqueen_Em7", "guitar"), "etiquetas: «gtr120» lleva guitar");
            check (! has ("MO_US_180_vocal_chop_whatareyou_F#maj", "hihat"), "etiquetas: «whatareyou» no lleva hihat");
            check (! has ("SS_KD_logdrum_default_C", "piano"), "etiquetas: un log drum no es un piano");
            check (has ("deep_house_bass_01", "deep house") && ! has ("deep_house_bass_01", "deep"), "etiquetas: «deep house» es el género, no «deep»");
            check (Tags::withFamilies (Tags::ofName ("kick_01")).test ((size_t) Tags::find ("drums")), "etiquetas: kick lleva su familia drums");
        }
        // the user's corrections: on top of the automatic ones, kept apart, taken back
        {
            auto r = run ("kick");
            if (! r.empty())
            {
                const auto e = r.front();
                const int dark = Tags::find ("dark"), kick = Tags::find ("kick");
                const int before = (int) run ("kick dark").size();
                user->set (e, dark, true, e.autoTags);
                user->set (e, kick, false, e.autoTags);
                const int after = (int) run ("dark").size();
                Catalog::Entry again;
                cat->find (e.path, again);
                check (again.tags.test ((size_t) dark) && ! again.tags.test ((size_t) kick) && again.tagsEdited, "etiquetas: clic derecho añade dark y quita kick");
                check (after >= 1 && (int) run ("kick dark").size() <= before, "etiquetas: la búsqueda usa las corregidas");
                check (out.getChildFile ("Etiquetas_prueba.xml").loadFileAsString().contains ("dark"), "etiquetas: se guardan en el archivo de Reanima");
                user->reset (e);
                cat->find (e.path, again);
                check (again.tags == again.autoTags && ! again.tagsEdited, "etiquetas: «Volver a las automáticas» las deja como estaban");
            }
        }
        // the browser: scope everywhere by default, the bar, the pictures
        {
            SampleBrowser sb (proc);
            sb.setSize (1156, 640);
            sb.setVisible (true);
            wait (300);
            auto* box = findChild<juce::ComboBox> (sb);
            check (box != nullptr && box->getSelectedItemIndex() == 2, "etiquetas: el buscador busca en todas las bibliotecas por defecto");
            const auto snap = [&] (const char* name)
            {
                const auto img = sb.createComponentSnapshot (sb.getLocalBounds(), true, 1.5f);
                auto file = out.getChildFile (juce::String (name) + ".png");
                file.deleteFile();
                juce::FileOutputStream os (file);
                juce::PNGImageFormat().writeImageToStream (img, os);
            };
            juce::TextEditor* text = nullptr;
            std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
            {
                if (auto* t = dynamic_cast<juce::TextEditor*> (&c); t != nullptr && text == nullptr && t->getTextToShowWhenEmpty().startsWith ("Buscar"))
                    text = t;
                for (auto* ch : c.getChildren()) visit (*ch);
            };
            visit (sb);
            if (text != nullptr)
            {
                text->setText ("bajo", false);
                sb.applyFiltersForTests();
                wait (300);
                std::printf ("«bajo» en el explorador: %d\n", sb.entryCount());
                snap ("etiquetas_1_bajo");
                text->setText ("hat", false);
                sb.filterForTests().anyOf[Tags::Genre].set ((size_t) Tags::find ("house"));
                sb.applyFiltersForTests();
                wait (300);
                std::printf ("«hat» + house: %d\n", sb.entryCount());
                snap ("etiquetas_2_hat_house");
                text->setText ({}, false);
                sb.filterForTests().anyOf[Tags::Genre].reset();
                sb.filterForTests().tags.set ((size_t) Tags::find ("one-shot"));
                sb.filterForTests().tags.set ((size_t) Tags::find ("808"));
                sb.applyFiltersForTests();
                wait (300);
                std::printf ("808 + one-shot: %d\n", sb.entryCount());
                snap ("etiquetas_3_808_oneshot");
            }
            check (text != nullptr, "etiquetas: el cuadro de búsqueda existe");
        }
        cat->setActive (false);
        std::printf ("\n%d fallos\n", failures);
        return failures;
    }

    // catalogo <carpeta>: the browser of 30-11-2026 (three columns) over a library catalogued here: the folder view, a
    // search across all libraries with filters, a file selected (its card), and the files with errors.
    if (argc > 3 && juce::String (argv[2]) == "catalogo")
    {
        const juce::File lib (juce::String::fromUTF8 (argv[3]));
        SampleBrowser sb (proc);
        sb.setSize (1156, 600);
        sb.setVisible (true);
        auto& cat = sb.catalogueForTests();
        cat.addLibrary (lib, lib.getFileName(), false);
        cat.setActive (true);
        for (int k = 0; k < 600 && ! cat.waitUntilDone (100); ++k)
            wait (50);
        wait (300);
        const auto snap = [&] (const char* name)
        {
            const auto img = sb.createComponentSnapshot (sb.getLocalBounds(), true, 2.0f);
            auto file = out.getChildFile (juce::String (name) + ".png");
            file.deleteFile();
            juce::FileOutputStream os (file);
            juce::PNGImageFormat().writeImageToStream (img, os);
        };
        sb.openFolder (lib);
        wait (300);
        if (auto* table = findChild<juce::TableListBox> (sb))
            table->selectRow (std::max (0, std::min (sb.entryCount() - 1, juce::String (std::getenv ("FILA") != nullptr ? std::getenv ("FILA") : "0").getIntValue())));
        wait (300);
        snap ("explorador_1_carpeta");
        auto* scope = findChild<juce::ComboBox> (sb);
        if (scope != nullptr)
            scope->setSelectedItemIndex (2, juce::sendNotificationSync);
        sb.filterForTests().kinds = 1u << Catalog::Loop;
        sb.applyFiltersForTests();
        wait (300);
        std::printf ("loops en todas: %d\n", sb.entryCount());
        if (auto* table = findChild<juce::TableListBox> (sb))
            table->selectRow (0);
        wait (300);
        snap ("explorador_2_loops_todas");
        sb.filterForTests().kinds = 0;
        sb.filterForTests().instruments = (1u << Catalog::Piano) | (1u << Catalog::Keys);
        sb.applyFiltersForTests();
        wait (300);
        if (auto* table = findChild<juce::TableListBox> (sb))
            table->selectRow (0);
        wait (300);
        std::printf ("pianos y teclados: %d\n", sb.entryCount());
        snap ("explorador_3_pianos");
        cat.setActive (false);
        return 0;
    }

    // edicion <loop.wav>: EDICIÓN in LOOP (30-11-2026): INICIO and FINAL dragged are the Ventana, and what then sounds is
    // that part of the file; the page at 60, 100 and 200 %, and in a one shot (labels at mid-height).
    if (argc > 3 && juce::String (argv[2]) == "edicion")
    {
        const juce::File loopFile (juce::String::fromUTF8 (argv[3]));
        proc.loadSampleNow (loopFile);
        for (int k = 0; k < 600 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        const auto setP = [&] (const char* id, float v)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        setP ("playMode", 1.0f);
        setP ("loopWarp", 0.0f);
        setP ("envLock", 1.0f);
        setP ("ampA", 1.0f);
        setP ("ampS", 1.0f);
        setP ("monoBass", 0.0f);         // Graves mono turns the lows' phase on purpose: the file itself, to compare
        wait (300);
        showTab (tabs, 1);
        wait (300);
        auto* view = findChild<EditView> (*editor);
        auto s = proc.getSample();
        if (view == nullptr || s == nullptr)
        {
            std::printf ("sin vista o sin sample\n");
            return 1;
        }
        const int full = s->loopInfo.length > 0 ? std::min (s->loopInfo.length, s->length) : s->length;
        const double beats = proc.loopBeatsNow(), beat = full / std::max (1.0, beats);
        std::printf ("loop: %d muestras, %.2f tiempos\n", full, beats);
        shot ("edicion_loop_1_completo");
        // INICIO to beat 2 (the second beat's start, 1.0 beats in): FINAL stays at the end
        view->dragEdgeForTests (true, (2.0 * beat) / s->length, false, 12);       // a step at a time, as the mouse goes
        wait (200);
        ParamSnapshot q {};
        for (int i = 0; i < P::Count; ++i)
            q[(size_t) i] = proc.paramValue (i);
        auto w = SynthEngine::loopWindow (*s, q);
        check (w.on && std::abs (w.start - 2.0 * beat) < 2.0 && std::abs (w.start + w.length - (2.0 * beat + 4.0 * beat)) < 2.0,
               "EDICIÓN/LOOP: INICIO arrastrado (en 12 pasos) al tiempo 3 lleva la Ventana ahí; FINAL, lo más cerca de donde estaba (un compás)",
               juce::String (w.start) + " a " + juce::String (w.start + w.length) + " de " + juce::String (full));
        shot ("edicion_loop_2_inicio");
        // FINAL to beat 3.5: a beat and a half? no: the nearest length from INICIO (2 beats in): 1/4. (1.5 beats) or 1/4 (1)
        view->dragEdgeForTests (false, (3.0 * beat) / s->length);
        wait (200);
        for (int i = 0; i < P::Count; ++i)
            q[(size_t) i] = proc.paramValue (i);
        w = SynthEngine::loopWindow (*s, q);
        check (w.on && std::abs (w.start - 2.0 * beat) < 2.0 && std::abs (w.length - beat) < 2.0, "EDICIÓN/LOOP: FINAL arrastrado al tiempo 4 deja un tiempo, desde el 3",
               juce::String (w.start) + " a " + juce::String (w.start + w.length));
        shot ("edicion_loop_3_final");
        // What sounds: the file from beat 3, a beat, round and round
        {
            const double rate = s->sampleRate;
            proc.setPlayConfigDetails (0, 2, rate, 256);
            proc.prepareToPlay (rate, 256);
            juce::AudioBuffer<float> buf (2, 256), out (2, (int) (1.5 * rate));
            out.clear();
            for (int pos = 0; pos < out.getNumSamples(); pos += 256)
            {
                juce::MidiBuffer midi;
                if (pos == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
                buf.clear();
                proc.processBlock (buf, midi);
                out.copyFrom (0, pos, buf, 0, 0, std::min (256, out.getNumSamples() - pos));
            }
            juce::MidiBuffer off;
            off.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            buf.clear();
            proc.processBlock (buf, off);
            const auto& src = s->loopAudio.getNumSamples() >= s->length ? s->loopAudio : s->audio;
            const auto like = [&] (int at, int from)
            {
                double xy = 0.0, xx = 0.0, yy = 0.0;
                for (int i = 0; i < (int) (0.1 * rate); ++i)
                {
                    const double u = out.getSample (0, at + i), v = src.getSample (0, from + i);
                    xy += u * v;
                    xx += u * u;
                    yy += v * v;
                }
                return xy / std::sqrt (std::max (1.0e-12, xx * yy));
            };
            const int lat = proc.getLatencySamples();
            const double first = like (lat + (int) (0.02 * rate), w.start + (int) (0.02 * rate));
            const double again = like (lat + w.length + (int) (0.02 * rate), w.start + (int) (0.02 * rate));
            check (first > 0.9 && again > 0.9, "EDICIÓN/LOOP: suena el archivo desde INICIO, y vuelve a INICIO al llegar a FINAL",
                   "parecido " + juce::String (first, 3) + " y en la 2.ª vuelta " + juce::String (again, 3));
        }
        editor->setSize (juce::roundToInt (ReanimaEditor::nuevaW * 0.8), juce::roundToInt (ReanimaEditor::nuevaH * 0.8));
        wait (250);
        shot ("edicion_loop_4_80");
        editor->setSize (ReanimaEditor::nuevaW * 2, ReanimaEditor::nuevaH * 2);
        wait (250);
        shot ("edicion_loop_5_200");
        editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
        setP ("playMode", 0.0f);
        setP ("endPos", 0.8f);
        setP ("fadeIn", 0.0f);
        setP ("fadeOut", 0.0f);
        wait (300);
        shot ("edicion_clasico_etiquetas");
        setP ("engine", (float) P::EngineGranular);
        wait (300);
        shot ("edicion_motor_e_atenuado");
        std::printf ("\n%d fallos\n", failures);
        return failures == 0 ? 0 : 1;
    }

    // iman <loop.wav>: a loop in LOOP with a hit turned off and one added (SAMPLE), and EDICIÓN with the magnet on, at
    // 100 % and 75 %.
    if (argc > 3 && juce::String (argv[2]) == "iman")
    {
        proc.loadSampleNow (juce::File (juce::String::fromUTF8 (argv[3])));
        for (int k = 0; k < 600 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        if (auto* p = proc.apvts.getParameter ("playMode"))
            p->setValueNotifyingHost (p->convertTo0to1 (1.0f));
        wait (300);
        const auto cuts = proc.getBeatCuts().empty() && proc.getSample() != nullptr ? proc.getSample()->loopInfo.slices : proc.getBeatCuts();
        HitEdits edits;
        if (cuts.size() > 4 && proc.getSample() != nullptr)
        {
            const int tol = HitEdits::tolerance (proc.getSample()->sampleRate);
            edits.toggle (cuts[3], true, tol);
            edits.add ((cuts[1] + cuts[2]) / 2, tol);
        }
        proc.setHitEdits (edits);
        std::printf ("golpes: %d cortes, correcciones %s\n", (int) proc.getBeatCuts().size(), edits.toString().toRawUTF8());
        wait (300);
        showTab (tabs, 0);
        wait (200);
        shot ("iman_1_sample_loop_golpes");
        // Ventana: a bar from beat 5 (bar 2)
        if (auto* p = proc.apvts.getParameter ("loopWinLen"))
            p->setValueNotifyingHost (p->convertTo0to1 (3.0f));
        if (auto* p = proc.apvts.getParameter ("loopWinPos"))
            p->setValueNotifyingHost (p->convertTo0to1 (4.0f));
        wait (300);
        shot ("iman_4_sample_ventana");
        if (auto* p = proc.apvts.getParameter ("loopWinLen"))
            p->setValueNotifyingHost (0.0f);
        wait (100);
        showTab (tabs, 1);         // the page is made when its tab opens
        wait (200);
        if (auto* view = findChild<EditView> (*editor))
        {
            view->setSnapsToGrid (true);
            if (view->onMagnetChanged)
                view->onMagnetChanged();
            view->selectAll();
        }
        else
            std::printf ("sin vista de EDICIÓN\n");
        wait (200);
        shot ("iman_2_edicion_100");
        editor->setSize (juce::roundToInt (ReanimaEditor::nuevaW * 0.75), juce::roundToInt (ReanimaEditor::nuevaH * 0.75));
        wait (250);
        shot ("iman_3_edicion_75");
        // Aros: Macro 1 to the cutoff and to Drive, Macro 2 to the resonance (negative), with no note.
        editor->setSize (ReanimaEditor::nuevaW, ReanimaEditor::nuevaH);
        for (const auto& [id, v] : { std::pair<const char*, float> { "fltOn", 1.0f }, { "fltFreq", 800.0f }, { "m1Src", (float) P::SrcMacro1 },
                                     { "m1Dst", (float) P::DstCutoff }, { "m1Amt", 0.5f }, { "m2Src", (float) P::SrcMacro2 }, { "m2Dst", (float) P::DstRes },
                                     { "m2Amt", -0.6f }, { "m3Src", (float) P::SrcMacro1 }, { "m3Dst", (float) P::DstDrive }, { "m3Amt", 0.4f },
                                     { "macro1", 0.7f }, { "macro2", 0.5f } })
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->convertTo0to1 (v));
        juce::AudioBuffer<float> silent (2, 512);
        juce::MidiBuffer none;
        silent.clear();
        proc.processBlock (silent, none);
        showTab (tabs, 2);
        wait (400);
        shot ("aros_1_filtro_mod");
        // Explorador: open, on its first source (Live's folders of this computer)
        std::function<juce::Button* (juce::Component&)> findBrowse = [&] (juce::Component& c) -> juce::Button*
        {
            for (auto* child : c.getChildren())
            {
                if (child->getName() == "explorar")
                    return dynamic_cast<juce::Button*> (child);
                if (auto* b = findBrowse (*child))
                    return b;
            }
            return nullptr;
        };
        if (auto* b = findBrowse (*editor))
        {
            b->triggerClick();
            wait (1500);
            shot ("explorador_1");
        }
        else
            std::printf ("sin botón del explorador\n");
        return 0;
    }

    // escalas: every tab at the sizes the menu offers below 100 % (and 100 %), to judge text and colour.
    if (argc > 2 && juce::String (argv[2]) == "escalas")
    {
        for (const int pct : { 100, 90, 80, 75, 70, 60 })
        {
            editor->setSize (juce::roundToInt (ReanimaEditor::nuevaW * pct / 100.0), juce::roundToInt (ReanimaEditor::nuevaH * pct / 100.0));
            wait (150);
            for (int t = 0; t < tabs->getNumTabs(); ++t)
            {
                showTab (tabs, t);
                wait (80);
                shot ("esc" + juce::String (pct) + "_" + names[t]);
            }
        }
        return 0;
    }

    // FX: the effect chosen in each chain, in that chain's colour (its page is there while its tab is open).
    showTab (tabs, OldTab::TabFx);
    wait (100);
    if (auto* fx = findChild<FxPage> (*editor))
    {
        showTab (tabs, OldTab::TabFx);
        for (const int slot : { P::fxMainSlots, P::fxMainSlots + P::fxBusSlots, 0 })
        {
            fx->select (slot);
            wait (120);
            shot (juce::String ("5_fx_ranura_") + juce::String (slot + 1));
        }

    }

    showTab (tabs, 0);
    checkLayout (proc, *editor, *tabs);
    checkWaveform (proc, *editor);
    checkMeter (proc, *editor);

    if (auto* engine = proc.apvts.getParameter ("engine"))
    {
        const int engines = P::choicesOf (P::Engine).size();
        for (int e = 0; e < engines; ++e)
        {
            engine->setValueNotifyingHost ((float) e / (float) (engines - 1));
            wait (150);
            shot ("7_motor_" + juce::String::charToString ((juce::juce_wchar) ('a' + e)));
        }
        engine->setValueNotifyingHost (0.0f);

        // Engine A with a long decay held: the result goes on from the sample without a step.
        {
            const char* ids[] = { "sustainType", "ampD", "ampS", "ampCurve" };
            const float values[] = { 1.0f, 5280.0f, 0.14f, 2.56f };
            float before[4];
            for (int i = 0; i < 4; ++i)
            {
                auto* param = proc.apvts.getParameter (ids[i]);
                before[i] = param->getValue();
                param->setValueNotifyingHost (param->convertTo0to1 (values[i]));
            }
            wait (300);
            shot ("7_motor_a_decay_largo");
            for (int i = 0; i < 4; ++i)
                proc.apvts.getParameter (ids[i])->setValueNotifyingHost (before[i]);
            wait (300);
        }

        // 29-11-2026: switching to Sintetizador moves no knob (before, it set a synth's ADSR)
        const float sustainBefore = proc.paramValue (P::AmpS), attackBefore = proc.paramValue (P::AmpA);
        proc.apvts.getParameter ("envMode")->setValueNotifyingHost (1.0f);
        wait (300);
        shot ("8_sintetizador");
        check (proc.paramValue (P::AmpS) == sustainBefore && proc.paramValue (P::AmpA) == attackBefore,
               "pasar a Sintetizador no mueve los mandos de la envolvente", juce::String (proc.paramValue (P::AmpS), 2));
        proc.apvts.getParameter ("envMode")->setValueNotifyingHost (0.0f);
        wait (300);
        check (std::abs (proc.paramValue (P::AmpD) - proc.getSample()->detected.decay * 1000.0f) < 1.0f, "volver a Remodelar recupera lo detectado");
    }

    // A project saved before Soplo existed, with "Del sample": it opens with "Del sample".
    {
        juce::MemoryBlock saved;
        proc.getStateInformation (saved);
        auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
        auto tree = juce::ValueTree::fromXml (*xml);
        tree.setProperty ("stateVersion", 3, nullptr);
        tree.getChildWithProperty ("id", "mechType").setProperty ("value", 4, nullptr);
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), old);
        proc.setStateInformation (old.getData(), (int) old.getSize());
        wait (300);
        check (juce::roundToInt (proc.paramValue (P::MechType)) == 5, "un proyecto antiguo con Del sample sigue en Del sample",
               juce::String (proc.paramValue (P::MechType)));
        proc.setStateInformation (saved.getData(), (int) saved.getSize());
        wait (300);
    }

    if (auto* start = proc.apvts.getParameter ("startPos"))
        start->setValueNotifyingHost (0.12f);
    wait (100);
    shot ("6_inicio");
    if (auto* start = proc.apvts.getParameter ("startPos"))
        start->setValueNotifyingHost (0.0f);

    // TIMBRE says how well each gesture suits the sample, in the menu and on the line under it.
    {
        auto* advice = findChild<MechanismAdvice> (*editor);
        juce::String menuText;
        std::function<void (juce::Component&)> find = [&] (juce::Component& c)
        {
            if (auto* box = dynamic_cast<juce::ComboBox*> (&c))
                if (box->getNumItems() == P::choicesOf (P::MechType).size() && box->getItemText (0).contains ("Piano"))
                    menuText = box->getText() + " | " + box->getItemText (0);
            for (auto* child : c.getChildren())
                find (*child);
        };
        find (*editor);
        check (advice != nullptr && menuText.contains ("%"), "TIMBRE dice cuánto encaja cada gesto de Mecanismo", menuText);
    }

    checkTooltips (proc, *editor, *tabs);

    if (auto* reanima = dynamic_cast<ReanimaEditor*> (editor.get()))
    {
        // The guide of each tab (from the general "?" menu): it opens on its tab, every step finds its real control on screen, the bubble
        // stays inside the window and off the control, the control takes its own clicks, the three levels
        // are there, and nothing in the sound changes.
        auto& guide = reanima->getGuide();
        // The analysis for engines B, C and D finishes in the background and replaces the sample by its fuller
        // self: waited for here, so that only what the guides do is measured (29-11: it now ended during them).
        waitFor ([&] { const auto s = proc.getSample(); return s != nullptr && s->forAllEngines && ! proc.isLoading(); }, 30000);
        const auto sampleBefore = proc.getSample();
        std::vector<float> before;
        for (auto* p : proc.getParameters())
            before.push_back (p->getValue());
        // (the window as it is drawn: with CHD's keyboard panel open, taller)
        const auto window = juce::Rectangle<float> (0, 0, (float) ReanimaEditor::nuevaW, (float) reanima->designHeight());
        int stepsChecked = 0;
        // Every control on screen (knob, menu, switch, button, slider) is either wholly inside what a step
        // lights up or wholly outside it: none is cut by the outline. And what is outlined inside lies
        // within the panel.
        auto* surface = guide.getParentComponent();
        const auto cutControls = [&]
        {
            juce::String cut;
            const auto target = guide.targetArea();
            if (target.isEmpty())
                return cut;
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                for (auto* child : c.getChildren())
                {
                    if (! child->isVisible() || child == &guide)
                        continue;
                    const bool control = child->getComponentID().startsWith ("p:") || dynamic_cast<juce::Slider*> (child) != nullptr
                                      || dynamic_cast<juce::ComboBox*> (child) != nullptr || dynamic_cast<juce::Button*> (child) != nullptr;
                    if (control && dynamic_cast<juce::TabBarButton*> (child) == nullptr && ! child->getComponentID().startsWith ("sec:"))
                    {
                        const auto r = surface->getLocalArea (child, child->getLocalBounds());
                        if (r.intersects (target) && ! target.contains (r))
                        {
                            auto name = child->getComponentID();
                            if (auto* b = dynamic_cast<juce::Button*> (child))
                                name = b->getButtonText();
                            cut << "corta " << (name.isEmpty() ? juce::String ("un control") : name) << " ";
                        }
                    }
                    walk (*child);
                }
            };
            walk (*surface);
            for (const auto& f : guide.focusAreas())
                if (! guide.spotArea().contains (f.reduced (3.0f)))
                    cut << "foco fuera del panel ";
            return cut;
        };
        for (int t = 0; t < TabGuides::numPages; ++t)
        {
            // (the tabs' switches: checkNueva)
            if (t > 0)
                showTab (tabs, 0);
            reanima->startTabGuide (t);
            wait (60);
            wait (60);
            const int pageWanted = guide.stepCount() > 0 ? guide.stepAt (0).tab : -2;
            check (guide.isRunning() && guide.tourName() == TabGuides::tabName (t)
                       && (pageWanted < 0 || reanima->nuevaUi()->currentPage() == pageWanted),
                   "la guía de " + TabGuides::tabName (t) + " se abre en su página");

            bool levels[4] {};
            juce::String bad;
            for (int s = 0; s < guide.stepCount(); ++s)
            {
                guide.showStep (s);
                ++stepsChecked;
                const auto spot = guide.spotArea(), bubble = guide.bubbleArea();
                const bool big = spot.getWidth() * spot.getHeight() > 0.3f * window.getWidth() * window.getHeight();
                const auto centre = spot.getCentre().roundToInt();
                juce::String why;
                if (spot.isEmpty())
                    why = "no encuentra el control";
                else if (! window.contains (spot.reduced (6.0f)))
                    why = "resaltado fuera de la ventana";
                else if (! window.contains (bubble))
                    why = "burbuja fuera de la ventana";
                else if (! guide.bubbleWhole())
                    why = "el texto no cabe en la burbuja";
                else if (! big && bubble.intersects (spot))
                    why = "la burbuja tapa el control";
                else if (! big && guide.hitTest (centre.x, centre.y))
                    why = "el control resaltado no recibe clics";
                else
                    why = cutControls();
                if (why.isNotEmpty())
                    bad << "paso " << (s + 1) << ": " << why << "; ";
            }
            // Levels, by walking with the arrows from the start (as a user does) and taking a picture of
            // the first step of each.
            guide.showStep (0);
            int lastLevel = 0;
            for (int s = 0; s < guide.stepCount(); ++s)
            {
                const int level = guide.levelOf (s);
                if (level >= 1 && level <= 3)
                    levels[level] = true;
                if (level != lastLevel)
                {
                    wait (40);
                    shot ("10_guia_" + juce::String (t + 1) + "_nivel_" + juce::String (level));
                    lastLevel = level;
                }
                check (guide.currentStep() == s, "las flechas avanzan paso a paso");
                guide.keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
                if (s + 1 < guide.stepCount())
                    wait (10);
            }
            check (bad.isEmpty(), "guía de " + TabGuides::tabName (t) + ": " + juce::String (guide.stepCount()) + " pasos con su control", bad);
            check (levels[1] && levels[2] && levels[3], "guía de " + TabGuides::tabName (t) + ": Fundamentos, Práctica y Avanzado");
            check (! guide.isRunning(), "Terminar en el último paso cierra la guía de " + TabGuides::tabName (t));

            // Back, and close with Esc.
            reanima->startTabGuide (t);
            wait (60);
            guide.showStep (2);
            guide.keyPressed (juce::KeyPress (juce::KeyPress::leftKey));
            check (guide.currentStep() == 1, "Anterior vuelve un paso");
            guide.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            check (! guide.isRunning(), "Esc cierra la guía de la página");
        }
        bool same = true;
        int k = 0;
        for (auto* p : proc.getParameters())
            same = same && std::abs (p->getValue() - before[(size_t) k++]) < 1.0e-6f;
        check (same, "las guías no cambian ningún ajuste", juce::String (stepsChecked) + " pasos recorridos");
        check (proc.getSample() == sampleBefore && ! proc.isLoading(), "abrir y cerrar las guías no carga ni cambia el sample",
               juce::String (proc.getSample() == sampleBefore ? "mismo sample" : "OTRO SAMPLE (")
                   + (proc.getSample() != sampleBefore && proc.getSample() != nullptr && sampleBefore != nullptr
                          ? proc.getSample()->name + " / " + sampleBefore->name + ", todos los motores " + juce::String ((int) proc.getSample()->forAllEngines)
                                + "/" + juce::String ((int) sampleBefore->forAllEngines) + ")"
                          : juce::String())
                   + (proc.isLoading() ? ", CARGANDO" : ""));
        showTab (tabs, 0);
    }

    if (auto* reanima = dynamic_cast<ReanimaEditor*> (editor.get()))
    {
        auto* guide = &reanima->getGuide();
        reanima->startQuickGuide();
        wait (100);
        {
            // The quick guide: every step whole, and lit up the same at another size of the window.
            juce::String bad;
            auto* surface = guide->getParentComponent();
            std::vector<juce::Rectangle<int>> at100;
            for (int s = 0; s < guide->stepCount(); ++s)
            {
                guide->showStep (s);
                at100.push_back (guide->targetArea());
                const auto target = guide->targetArea();
                if (s > 0 && target.isEmpty())
                    bad << "paso " << s << ": no encuentra su panel; ";
                if (! juce::Rectangle<float> (0, 0, (float) ReanimaEditor::nuevaW, (float) reanima->designHeight()).contains (guide->bubbleArea())
                    || ! guide->bubbleWhole())
                    bad << "paso " << s << ": el texto no cabe en la burbuja; ";
                std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                {
                    for (auto* child : c.getChildren())
                    {
                        if (! child->isVisible() || child == guide)
                            continue;
                        const bool control = child->getComponentID().startsWith ("p:") || dynamic_cast<juce::Slider*> (child) != nullptr
                                          || dynamic_cast<juce::ComboBox*> (child) != nullptr || (dynamic_cast<juce::Button*> (child) != nullptr
                                              && dynamic_cast<juce::TabBarButton*> (child) == nullptr && ! child->getComponentID().startsWith ("sec:"));
                        if (control && ! target.isEmpty())
                        {
                            const auto r = surface->getLocalArea (child, child->getLocalBounds());
                            if (r.intersects (target) && ! target.contains (r))
                                bad << "paso " << s << ": corta " << child->getComponentID() << "; ";
                        }
                        walk (*child);
                    }
                };
                walk (*surface);
            }
            const auto size = editor->getBounds();
            editor->setSize (ReanimaEditor::nuevaW * 3 / 4, ReanimaEditor::nuevaH * 3 / 4);
            wait (60);
            for (int s = 0; s < guide->stepCount(); ++s)
            {
                guide->showStep (s);
                if (guide->targetArea() != at100[(size_t) s])
                    bad << "paso " << s << ": cambia al 75 %; ";
            }
            editor->setBounds (size);
            wait (60);
            guide->showStep (0);
            check (bad.isEmpty(), "guía rápida: cada paso resalta su panel entero y su texto cabe, también al 75 %", bad);

            // The welcome tour (with the lines of «resucitar un alma», 08-12-2026): every bubble whole.
            guide->stop();
            reanima->startWelcome();
            wait (60);
            juce::String cut;
            for (int s = 0; s < guide->stepCount(); ++s)
            {
                guide->showStep (s);
                if (! juce::Rectangle<float> (0, 0, (float) ReanimaEditor::nuevaW, (float) reanima->designHeight()).contains (guide->bubbleArea())
                    || ! guide->bubbleWhole())
                    cut << "paso " << (s + 1) << "; ";
            }
            check (guide->stepCount() >= 10 && cut.isEmpty(), "bienvenida: el texto de cada paso cabe en su burbuja", cut);
            guide->stop();
            reanima->startQuickGuide();
            wait (60);
        }
        shot ("9_guia_1");
        for (int i = 0; i < 3; ++i)
            guide->keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
        wait (100);
        shot ("9_guia_4");
        for (int i = 0; i < 5; ++i)
            guide->keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
        wait (100);
        shot ("9_guia_9");
        check (guide->isRunning(), "la guía recorre sus pasos");
        guide->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        check (! guide->isRunning(), "Esc cierra la guía");
        showTab (tabs, 0);
    }

    {
        // EXPORTAR is gone, and so is the heart that stood between the presets and the die.
        int exports = 0, hearts = 0;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            exports += c.getComponentID() == "export" ? 1 : 0;
            hearts += dynamic_cast<juce::Button*> (&c) != nullptr && c.getName() == "Favorito" ? 1 : 0;
            for (auto* child : c.getChildren())
                walk (*child);
        };
        walk (*editor);
        check (exports == 0 && hearts == 0, "sin botón EXPORTAR ni corazón suelto en la barra de presets",
               juce::String (exports) + " exportar, " + juce::String (hearts) + " corazones");
    }

    // 17-12-2026: the valve's stripe in SALIDA is its Amount: dragging it moves Amount, a double click puts it at 22 %,
    // and the button reads «Válvula» with no number
    {
        juce::Component* bar = nullptr;
        juce::TextButton* valveButton = nullptr;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (c.getComponentID() == "valve-amount")
                bar = &c;
            for (auto* child : c.getChildren())
                walk (*child);
        };
        walk (*editor);
        if (bar != nullptr && bar->getParentComponent() != nullptr)
            for (auto* sibling : bar->getParentComponent()->getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*> (sibling); b != nullptr && valveButton == nullptr)
                    valveButton = b;
        const float before = proc.paramValue (P::MstAmount);
        float dragged = -1.0f, reset = -1.0f;
        juce::String text;
        if (bar != nullptr)
        {
            const float w = (float) bar->getWidth(), y = bar->getHeight() * 0.5f;
            text = valveButton != nullptr ? valveButton->getButtonText() : juce::String();
            bar->mouseDown (mouseAt (*bar, { w * 0.8f, y }, { w * 0.8f, y }, {}));
            bar->mouseDrag (mouseAt (*bar, { w * 0.2f, y }, { w * 0.8f, y }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier)));
            bar->mouseUp (mouseAt (*bar, { w * 0.2f, y }, { w * 0.8f, y }, {}));
            wait (60);
            dragged = proc.paramValue (P::MstAmount);
            bar->mouseDoubleClick (mouseAt (*bar, { w * 0.5f, y }, { w * 0.5f, y }, {}, 2));
            wait (60);
            reset = proc.paramValue (P::MstAmount);
            if (auto* q = proc.apvts.getParameter ("mstAmount"))
                q->setValueNotifyingHost (q->convertTo0to1 (before));
        }
        check (bar != nullptr && std::abs (dragged - 20.0f) < 1.5f && std::abs (reset - 22.0f) < 0.01f,
               "la franja de la válvula mueve Amount (arrastrar, doble clic = 22 %)",
               juce::String (dragged, 1) + " / " + juce::String (reset, 1));
        check (text == P::u8 ("Válvula"), "el botón Válvula ya no lleva el porcentaje", text);
    }

    // MASTER: the filament follows what the valve adds (cold when off or silent), the meters what the limiter does.
    // (last, with the editor still open: its loud chord would weigh on "= nivel"'s 3 s of loudness above)
    // (16-12-2026: MASTER's panel of the Nueva, opened from SALIDA; FX's own is hidden there)
    auto* reanimaEdM = dynamic_cast<ReanimaEditor*> (editor.get());
    if (reanimaEdM != nullptr)
        reanimaEdM->nuevaUi()->showMaster (true);
    wait (100);
    MasterPanel* masterShown = nullptr;
    {
        // (the editor is not on the desktop here, so "shown" = visible up to the Nueva, not isShowing)
        std::function<void (juce::Component&)> look = [&] (juce::Component& c)
        {
            for (auto* ch : c.getChildren())
            {
                if (auto* m = dynamic_cast<MasterPanel*> (ch); m != nullptr && reanimaEdM != nullptr && reanimaEdM->nuevaUi()->shown (m))
                    masterShown = m;
                look (*ch);
            }
        };
        look (*editor);
    }
    check (masterShown != nullptr, "El engranaje de MASTER abre su panel");
    {
        if (auto* master = masterShown)
        {
            const auto set = [&] (const char* id, float v)
            {
                if (auto* param = proc.apvts.getParameter (id))
                    param->setValueNotifyingHost (param->convertTo0to1 (v));
            };
            const auto play = [&] (int blocks, bool chord)
            {
                juce::AudioBuffer<float> b (2, 512);
                for (int k = 0; k < blocks; ++k)
                {
                    juce::MidiBuffer midi;
                    if (k == 0 && chord)
                        for (const int note : { 48, 55, 60, 64, 67, 71 })
                            midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
                    if (k == blocks - 1 && chord)
                        for (const int note : { 48, 55, 60, 64, 67, 71 })
                            midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
                    b.clear();
                    proc.processBlock (b, midi);
                    if (k % 4 == 0)
                        wait (10);
                }
            };
            set ("mstValveOn", 0.0f);
            play (40, false);
            wait (300);
            const float coldOff = master->filamentGlow();
            set ("mstValveOn", 1.0f);
            set ("mstAmount", 70.0f);
            set ("volume", 12.0f);
            play (60, true);
            const float hot = master->filamentGlow(), reduction = master->reductionShown(), outShown = master->outputShown();
            shot ("5_fx_master_activo");
            // 29-11-2026: the filament is the intensity chosen, the halo the activity: in silence, Amount 100 % makes the
            // filament hot with no halo; Amount 20 % a dull one; off, cold.
            set ("volume", -6.0f);
            set ("mstAmount", 100.0f);
            play (40, false);
            wait (900);
            const float fullHeat = master->filamentHeat(), quietHalo = master->filamentGlow();
            shot ("5_fx_master_100_silencio");
            set ("mstAmount", 20.0f);
            wait (900);
            const float lowHeat = master->filamentHeat();
            check (fullHeat > 0.95f && lowHeat > 0.15f && lowHeat < 0.25f && quietHalo < 0.1f,
                   "MASTER: el filamento muestra Amount (100 % al rojo, 20 % tibio) y el halo sólo la actividad (en silencio, ninguno)",
                   juce::String (fullHeat, 2) + " / " + juce::String (lowHeat, 2) + " / halo " + juce::String (quietHalo, 2));
            set ("mstAmount", 35.0f);
            set ("mstValveOn", 0.0f);
            play (40, false);
            wait (600);
            check (master->filamentHeat() < 0.02f, "MASTER: apagada, el filamento queda frío", juce::String (master->filamentHeat(), 2));
            check (coldOff == 0.0f && hot > 0.3f, "MASTER: el filamento está frío con la válvula apagada y brilla con lo que añade al tocar",
                   juce::String (coldOff, 2) + " / " + juce::String (hot, 2));
            check (reduction > 0.5f && outShown <= -0.9f, "MASTER: los medidores muestran la reducción del limitador y la salida bajo el techo",
                   "reducción " + juce::String (reduction, 1) + " dB, salida " + juce::String (outShown, 1) + " dBTP");
        }
    }

    editor.reset();

    checkState (proc, sampleFile);
    checkPresets (proc, out.getChildFile ("presets"));
    checkFactory (sampleFile);
    checkHistory (sampleFile);
    checkEditing (sampleFile);
    checkLoading (sampleFile);
    checkDemo (sampleFile);
    checkMpe (sampleFile);
    checkDiceAndSnap (sampleFile);
    checkEngineSwitch (sampleFile);
    checkAudit (sampleFile);
    checkFreshSample (sampleFile, out);
    checkDeletePreset (sampleFile, out.getChildFile ("presets_borrar"));
    checkDrop (sampleFile, out.getChildFile ("arrastre"));
    checkLoopMode (out.getChildFile ("loop"));
    live_checks::checkPresetUsage (out);
    live_checks::checkPresetBarUse (sampleFile);
    live_checks::checkTelemetry (sampleFile);
    live_checks::checkClock();
    live_checks::checkDrawings (sampleFile, out);
    live_checks::checkNoInterference (sampleFile);
    {
        // 29-11-2026: CLIP of the SALIDA meter: lit by a peak at 0 dB on its own channel, still lit 6 s later, lit again
        // for 10 s by a new peak, out by itself 10 s after the last one; a click puts it out at once.
        OutputMeter m;
        m.setSize (60, 300);
        const auto feed = [&m] (float left, float right, double seconds)
        {
            const double end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
            do
            {
                ReanimaProcessor::MeterReading r;
                r.peak = { left, right };
                r.meanSquare = { left * left * 0.5f, right * right * 0.5f };
                m.update (r);
                left = right = 0.1f;            // only the first reading carries the peak
                juce::Thread::sleep (30);
            } while (juce::Time::getMillisecondCounterHiRes() < end);
        };
        feed (1.0f, 0.5f, 0.1);
        const bool litLeftOnly = m.clipLit (0) && ! m.clipLit (1);
        feed (0.1f, 0.1f, 6.0);
        const bool stillLit = m.clipLit (0);
        feed (1.2f, 0.1f, 6.0);            // a new peak at 6 s: lit until 16 s
        const bool renewed = m.clipLit (0);
        feed (0.1f, 0.1f, 4.5);
        const bool outAfter = ! m.clipLit (0);
        feed (0.99f, 0.1f, 0.1);
        const bool underIgnored = ! m.clipLit (0);
        feed (1.0f, 1.0f, 0.1);
        m.mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &m, &m,
                                       juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 1, false));
        const bool clicked = ! m.clipLit (0) && ! m.clipLit (1);
        check (litLeftOnly && stillLit && renewed && outAfter && underIgnored && clicked,
               "Vúmetro SALIDA: CLIP por canal, 10 s desde el último pico (un pico nuevo los reinicia), se apaga solo; clic lo apaga",
               juce::String ((int) litLeftOnly) + juce::String ((int) stillLit) + juce::String ((int) renewed) + juce::String ((int) outAfter)
                   + juce::String ((int) underIgnored) + juce::String ((int) clicked));
    }
    {
        // 17-12-2026: the meter's readings. A steady sine (peak 0.5, RMS 0.354, its K-weighted mean square 0.146 a
        // channel) for 3.5 s in blocks of 1600 samples (30 ms at 48 kHz): RMS -9.0 dB, true peak -6.0 dB, short-term
        // and momentary loudness -0.691 + 10 log10 (2 x 0.146) = -6.04 LUFS, the highest -6.0 dBTP. Then silence:
        // the peak falls 20 dB in 1.7 s (IEC 60268-18), its line stays 2 s, the RMS drops within 300 ms.
        OutputMeter m;
        m.setSize (70, 215);
        const auto feed = [&m] (float peak, float square, float kSquare, double seconds)
        {
            const double end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
            do
            {
                ReanimaProcessor::MeterReading r;
                r.peak = { peak, peak };
                r.meanSquare = { square, square };
                r.kMeanSquare = { kSquare, kSquare };
                r.samples = 1600;
                r.rate = 48000.0;
                m.update (r);
                juce::Thread::sleep (30);
            } while (juce::Time::getMillisecondCounterHiRes() < end);
        };
        feed (0.5f, 0.125f, 0.146f, 3.5);
        const float rms = m.vuDb (0), peak = m.peakDb (0), st = m.shortTermLufs(), mo = m.momentaryLufs(), top = m.maxTruePeakDb();
        const float expected = -0.691f + 10.0f * std::log10 (2.0f * 0.146f);
        const bool steady = std::abs (rms + 9.03f) < 0.1f && std::abs (peak + 6.02f) < 0.1f && std::abs (st - expected) < 0.1f
                            && std::abs (mo - expected) < 0.1f && std::abs (top + 6.02f) < 0.05f;
        feed (0.0f, 0.0f, 0.0f, 1.0);
        const float fallen = m.peakDb (0), held = m.holdDb (0), rmsAfter = m.vuDb (0);
        const bool falls = fallen < -6.02f - 9.0f && fallen > -6.02f - 15.0f && std::abs (held + 6.02f) < 0.1f && rmsAfter <= -59.0f;
        check (steady && falls, "Vúmetro SALIDA: RMS 300 ms, pico real, LUFS de 3 s y 400 ms, caída IEC de 20 dB en 1.7 s, línea 2 s",
               "RMS " + juce::String (rms, 2) + ", pico " + juce::String (peak, 2) + ", LUFS " + juce::String (st, 2) + " / " + juce::String (mo, 2)
                   + " (esperado " + juce::String (expected, 2) + "), máx " + juce::String (top, 2) + "; tras 1 s de silencio pico " + juce::String (fallen, 1)
                   + ", línea " + juce::String (held, 1) + ", RMS " + juce::String (rmsAfter, 1));
    }
    {
        // 29-11-2026: the browser's list of sources painted its empty rows from past the end of the list (Ableton hung
        // on opening it). A tall browser, painted twenty times: every row past the end is painted, and nothing is read.
        SampleBrowser sb (proc);
        sb.setSize (900, 1400);
        bool painted = true;
        for (int k = 0; k < 20; ++k)
            painted = painted && sb.createComponentSnapshot (sb.getLocalBounds()).isValid();
        check (painted, "Explorador: la lista de fuentes pinta sus filas vacías sin leer fuera de la lista",
               juce::String ((int) sb.sources.size()) + " fuentes");
    }
    {
        const PresetUsage usage (PresetBar::settingsFile());
        check (live_checks::librarySignature (userPresetFolder) == librarySigBefore && (int) usage.entries().size() <= 40,
               "La biblioteca de presets no cambia (fábrica y carpeta de presets del usuario); los registros de uso de este ordenador <= 40",
               juce::String ((int) usage.entries().size()) + " registros");
    }

    std::printf ("\n%s\n", failures == 0 ? "UI OK" : "UI CON FALLOS");
    return failures == 0 ? 0 : 1;
}
