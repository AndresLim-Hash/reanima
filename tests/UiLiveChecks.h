// 29-11-2026: ♥ FAVS with a real limit of 20 (PresetUsage) and the live drawings (LiveTelemetry, LiveClock, LiveView).
// Included by UiSnapshot.cpp after its helpers (check, wait, waitFor, findChild, setValue).
#pragma once

namespace live_checks
{
// The time this thread has really run, in ms (user + kernel): what a measurement costs the interface's thread, without
// the time other programs took the processor away (07-12-2026: the check of the drawings measured the wall clock, and
// failed whenever the computer was busy with something else). Elsewhere, the wall clock.
inline double threadCpuMs()
{
   #if JUCE_WINDOWS
    FILETIME created {}, exited {}, kernel {}, user {};
    if (GetThreadTimes (GetCurrentThread(), &created, &exited, &kernel, &user) != 0)
    {
        const auto ticks = [] (const FILETIME& f) { return ((unsigned long long) f.dwHighDateTime << 32) | f.dwLowDateTime; };
        return (double) (ticks (kernel) + ticks (user)) * 1.0e-4;       // 100 ns units
    }
   #endif
    return juce::Time::getMillisecondCounterHiRes();
}
}

namespace live_checks
{
// A settings file of its own, so that the tests never touch this computer's.
struct TempSettings
{
    explicit TempSettings (const juce::File& f) : file (f)
    {
        file.deleteFile();
        open();
    }
    void open()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "ReanimaPrueba";
        o.filenameSuffix = ".settings";
        props = std::make_unique<juce::PropertiesFile> (file, o);
    }
    juce::File file;
    std::unique_ptr<juce::PropertiesFile> props;
};

bool limitsHold (const PresetUsage& u)
{
    int favs = 0, others = 0;
    std::set<juce::String> names;
    for (const auto& r : u.entries())
    {
        (r.favourite ? favs : others)++;
        names.insert (r.name);
    }
    return favs <= PresetUsage::maxFavourites && others <= PresetUsage::maxCandidates && names.size() == u.entries().size();
}

int usesOf (const PresetUsage& u, const juce::String& name)
{
    for (const auto& r : u.entries())
        if (r.name == name)
            return r.uses;
    return -1;
}

// What the library is: the factory presets (names, categories) and the files of the user's preset folder.
juce::String librarySignature (const juce::File& userFolder)
{
    juce::String sig;
    for (const auto& f : Factory::presets())
        sig << f.name << "|" << f.category << ";";
    auto files = userFolder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + ReanimaProcessor::presetExtension);
    files.sort();
    for (const auto& f : files)
        sig << f.getFileName() << ":" << PresetUsage::printOfFile (f) << ";";
    return sig;
}

void checkPresetUsage (const juce::File& out)
{
    const auto dir = out.getChildFile ("uso_presets");
    dir.deleteRecursively();
    dir.createDirectory();
    TempSettings ts (dir.getChildFile ("prueba.settings"));
    auto& s = *ts.props;
    const auto name = [] (int i) { return "P" + juce::String (i).paddedLeft ('0', 2); };

    // 1. The limit is real: after every single use no more than 20 favourites and 20 candidates, never a name twice,
    //    and what is written holds no more. (a) A realistic use: 18 presets you come back to (3 to 12 times each)
    //    while you browse 160 others with the arrows. Browsing is not a use (PresetBar::tick counts a preset kept
    //    20 s with notes played; checked in checkPresetBarUse): FAVS must be your 20 most used.
    bool alwaysWithin = true;
    int written = 0;
    const auto loved = [] (int i) { return "L" + juce::String (i).paddedLeft ('0', 2); };
    const auto quota = [] (int i) { return 3 + (i * 7) % 10; };       // 3 to 12 uses
    {
        int browsed = 0;
        for (int round = 0; round < 12; ++round)
        {
            browsed += 14;      // seen, not used: nothing is counted
            for (int i = 0; i < 18; ++i)
                if (round < quota (i))
                {
                    PresetUsage u (s);
                    u.countUse (loved (i), {}, true);
                    alwaysWithin = alwaysWithin && limitsHold (u);
                }
        }
        const auto xml = juce::parseXML (s.getValue (PresetUsage::key));
        written = xml != nullptr ? xml->getNumChildElements() : -1;
    }
    PresetUsage after (s);
    const auto favs = after.favourites();
    bool sorted = true, onlyLoved = true;
    for (int i = 1; i < favs.size(); ++i)
        sorted = sorted && usesOf (after, favs[i - 1]) >= usesOf (after, favs[i]);
    for (const auto& f : favs)
        onlyLoved = onlyLoved && f.startsWith ("L");
    // every preset used 5 times or more (here fewer than 20) must be in FAVS
    int ofTop = 0, above = 0;
    for (int i = 0; i < 18; ++i)
        if (quota (i) >= PresetUsage::autoUses)
        {
            ++above;
            ofTop += favs.contains (loved (i)) ? 1 : 0;
        }
    check (alwaysWithin && written <= 40 && above <= 20 && favs.size() == above && sorted && onlyLoved && ofTop == above,
           "FAVS: límite real de 20 (y 20 candidatos), sin duplicados, ordenados por usos; son los que más usas, no los que hojeas",
           juce::String (favs.size()) + " favoritos, " + juce::String (written) + " registros guardados (máx. 40) tras 178 presets; "
               + juce::String (ofTop) + "/" + juce::String (above) + " de los más usados; " + (sorted ? "orden por usos" : "DESORDENADOS")
               + (onlyLoved ? "" : "; ENTRA UNO HOJEADO") + (alwaysWithin ? "" : "; SE PASÓ DEL LÍMITE"));

    // (b) The limit's price, measured (not a pass/fail): 25 presets you come back to in rotation, more than the 20
    //     candidates hold.
    s.removeValue (PresetUsage::key);
    {
        int reach = 0, could = 0;
        for (int round = 0; round < 12; ++round)
            for (int i = 0; i < 25; ++i)
                if (round < quota (i))
                    PresetUsage (s).countUse (loved (i), {}, true);
        const auto f25 = PresetUsage (s).favourites();
        for (int i = 0; i < 25; ++i)
            if (quota (i) >= PresetUsage::autoUses)
            {
                ++could;
                reach += f25.contains (loved (i)) ? 1 : 0;
            }
        std::printf ("   (medida) 25 presets usados de verdad en rotación: %d de %d con 5 usos o más llegan a FAVS\n", reach, could);
    }

    // (c) The limit's price, measured (not a pass/fail): 60 presets really used the same number of times, in strict
    //     rotation, more than the 20 candidates can hold: they push each other out before reaching 5 uses.
    s.removeValue (PresetUsage::key);
    for (int round = 0; round < 8; ++round)
        for (int i = 0; i < 60; ++i)
            PresetUsage (s).countUse ("R" + juce::String (i), {}, true);
    std::printf ("   (medida) 60 presets en rotación estricta, 8 usos cada uno: %d llegan a FAVS\n", PresetUsage (s).favourites().size());

    // 2. Order: most uses first, a tie the one used last.
    s.removeValue (PresetUsage::key);
    {
        PresetUsage u (s);
        for (int k = 0; k < 7; ++k) u.countUse ("A", {}, true);
        for (int k = 0; k < 9; ++k) u.countUse ("B", {}, true);
        for (int k = 0; k < 5; ++k) u.countUse ("C", {}, true);
        for (int k = 0; k < 5; ++k) u.countUse ("D", {}, true);
    }
    const auto order = PresetUsage (s).favourites().joinIntoString (",");
    check (order == "B,A,D,C", "FAVS: orden por usos y, en empate, el último usado primero", order);

    // 3. Marked by hand: 20 hearts fill FAVS; the 21st is refused (nothing changes) and no automatic one gets in.
    s.removeValue (PresetUsage::key);
    bool all = true;
    for (int i = 0; i < 20; ++i)
        all = PresetUsage (s).setFavourite ("H" + juce::String (i), true) && all;
    const bool refused = ! PresetUsage (s).setFavourite ("H20", true);
    for (int k = 0; k < 12; ++k)
        PresetUsage (s).countUse ("Z", {}, true);
    const auto handFavs = PresetUsage (s).favourites();
    check (all && refused && handFavs.size() == 20 && ! handFavs.contains ("H20") && ! handFavs.contains ("Z") && handFavs.contains ("H0"),
           "FAVS lleno de corazones a mano: el 21.º se rechaza y ningún automático echa a uno marcado a mano",
           juce::String (handFavs.size()) + (refused ? " (21.º rechazado)" : " (21.º ACEPTADO)"));

    // 4. A heart with FAVS full of automatic ones: the automatic with fewest uses (the oldest on a tie) leaves, back
    //    to the candidates with its uses. 5. An automatic one enters a full FAVS only with more uses than the weakest.
    s.removeValue (PresetUsage::key);
    for (int i = 0; i < 20; ++i)
        for (int k = 0; k < 5; ++k)
            PresetUsage (s).countUse ("Q" + juce::String (i), {}, true);
    const bool heart = PresetUsage (s).setFavourite ("X", true);
    const auto withX = PresetUsage (s).favourites();
    const bool q0Out = ! withX.contains ("Q0") && usesOf (PresetUsage (s), "Q0") == 5;
    for (int k = 0; k < 5; ++k)
        PresetUsage (s).countUse ("Y", {}, true);
    const bool tieStaysOut = ! PresetUsage (s).favourites().contains ("Y");
    PresetUsage (s).countUse ("Y", {}, true);
    const auto withY = PresetUsage (s).favourites();
    check (heart && withX.contains ("X") && withX.size() == 20 && q0Out && tieStaysOut && withY.contains ("Y") && ! withY.contains ("Q1")
               && withY.size() == 20,
           "FAVS lleno de automáticos: el corazón entra y sale el de menos usos; un automático entra sólo si supera al más débil",
           juce::String (heart ? "corazón entra, " : "CORAZÓN NO ENTRA, ") + (q0Out ? "sale el más débil con sus usos, " : "SALIDA MAL, ")
               + (tieStaysOut ? "empate no entra, " : "EMPATE ENTRA, ") + (withY.contains ("Y") ? "6 usos entra" : "6 USOS NO ENTRA"));

    // 6. Taken out by hand stays out.
    PresetUsage (s).setFavourite ("Y", false);
    for (int k = 0; k < 10; ++k)
        PresetUsage (s).countUse ("Y", {}, true);
    check (! PresetUsage (s).favourites().contains ("Y"), "FAVS: el que quitas a mano no vuelve solo");

    // 7. Kept between sessions: written to disk and read by a new settings object.
    const auto before = PresetUsage (s).favourites();
    s.saveIfNeeded();
    ts.open();
    const auto reopened = PresetUsage (*ts.props).favourites();
    check (before == reopened && reopened.size() == before.size() && before.size() >= 19, "FAVS: se conserva al cerrar y volver a abrir",
           juce::String (reopened.size()) + " favoritos iguales");

    // 8. A user preset renamed in the Explorer keeps its uses and its place; one deleted is forgotten; a factory one
    //    stays.
    auto& s2 = *ts.props;
    s2.removeValue (PresetUsage::key);
    const auto folder = dir.getChildFile ("presets");
    folder.createDirectory();
    const auto a = folder.getChildFile (juce::String ("Mi pad") + ReanimaProcessor::presetExtension);
    const auto b = folder.getChildFile (juce::String ("Mi bajo") + ReanimaProcessor::presetExtension);
    a.replaceWithText ("<REANIMA presetName=\"Mi pad\" sampleGain=\"1.5\"/>");
    b.replaceWithText ("<REANIMA presetName=\"Mi bajo\" sampleGain=\"-3\"/>");
    const juce::String factoryName = ReanimaProcessor::factoryPresetName (0);
    for (int k = 0; k < 6; ++k)
        PresetUsage (s2).countUse ("Mi pad", PresetUsage::printOfFile (a), true);
    for (int k = 0; k < 5; ++k)
        PresetUsage (s2).countUse ("Mi bajo", PresetUsage::printOfFile (b), true);
    PresetUsage (s2).setFavourite (factoryName, true);
    const auto renamed = folder.getChildFile (juce::String ("Pad calido") + ReanimaProcessor::presetExtension);
    a.moveFileTo (renamed);
    b.deleteFile();
    const auto tidyNow = [&]
    {
        PresetUsage u (s2);
        juce::StringArray files, unclaimed;
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + ReanimaProcessor::presetExtension))
            files.add (f.getFileNameWithoutExtension());
        for (const auto& n : files)
            if (usesOf (u, n) < 0)
                unclaimed.add (n);
        u.tidy ([&] (const juce::String& n) { return n == factoryName || files.contains (n); }, unclaimed,
                [&] (const juce::String& n) { return PresetUsage::printOfFile (folder.getChildFile (n + ReanimaProcessor::presetExtension)); });
    };
    tidyNow();
    const PresetUsage tidied (s2);
    const auto tidiedFavs = tidied.favourites();
    check (tidiedFavs.contains ("Pad calido") && usesOf (tidied, "Pad calido") == 6 && ! tidiedFavs.contains ("Mi pad")
               && usesOf (tidied, "Mi bajo") < 0 && tidiedFavs.contains (factoryName),
           "FAVS: un preset renombrado en el Explorador conserva sus usos; uno borrado sale; los de fábrica siguen",
           tidiedFavs.joinIntoString (", "));

    // 9. Earlier versions' lists come over once (a favourite with fewer than 5 uses was marked by hand) and their
    //    keys go.
    TempSettings old (dir.getChildFile ("antigua.settings"));
    auto& s3 = *old.props;
    s3.setValue ("favourites", "Viejo auto\nViejo mano");
    s3.setValue ("favouritesDismissed", "Quitado");
    s3.setValue ("uses_" + juce::String::toHexString (juce::String ("Viejo auto").hashCode64()), 8);
    s3.setValue ("uses_" + juce::String::toHexString (juce::String ("Viejo mano").hashCode64()), 1);
    s3.setValue ("uses_" + juce::String::toHexString (juce::String ("Otro").hashCode64()), 3);
    const PresetUsage migrated (s3);
    bool handOk = false, autoOk = false, outOk = false;
    for (const auto& r : migrated.entries())
    {
        handOk = handOk || (r.name == "Viejo mano" && r.favourite && r.byHand);
        autoOk = autoOk || (r.name == "Viejo auto" && r.favourite && ! r.byHand && r.uses == 8);
        outOk = outOk || (r.name == "Quitado" && r.takenOut);
    }
    const auto keys = s3.getAllProperties().getAllKeys().joinIntoString (",");
    check (handOk && autoOk && outOk && ! keys.contains ("uses_") && ! keys.contains ("favourites"),
           "FAVS: las listas de versiones anteriores pasan una vez y sus claves sin límite desaparecen", keys);
    dir.deleteRecursively();
}

// The bar counts a use only when the preset chosen stays loaded (here 0.3 s instead of 20 s) and notes are played:
// browsing with the arrows, or a preset left silent, counts nothing. On this computer's settings, put back after.
void checkPresetBarUse (const juce::File& sampleFile)
{
    auto& s = PresetBar::settingsFile();
    const auto saved = s.getValue (PresetUsage::key);
    const bool hadKey = s.containsKey (PresetUsage::key);
    s.setValue (PresetUsage::key, "<usage/>");
    const double useSecondsBefore = PresetBar::useSeconds;
    PresetBar::useSeconds = 0.3;

    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    waitFor ([&] { return p.getSample() != nullptr && ! p.isLoading(); });
    juce::AudioBuffer<float> b (2, 512);
    const auto play = [&] (bool note)
    {
        juce::MidiBuffer m;
        if (note)
            m.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
        b.clear();
        p.processBlock (b, m);
    };
    int usesBrowsed = 0, usesSilent = 0, usesPlayed = 0;
    {
        PresetBar bar (p);
        // a preset kept but never played (first, before any note sounds)
        p.applyFactoryPreset (8);
        bar.refresh();
        for (int k = 0; k < 20; ++k) { play (false); wait (25); bar.tick(); }
        usesSilent = std::max (0, usesOf (PresetUsage (s), ReanimaProcessor::factoryPresetName (8)));
        // browsing: five presets, a tenth of a second each, notes playing
        for (int i = 0; i < 5; ++i)
        {
            p.applyFactoryPreset (i + 1);
            bar.refresh();
            play (true);
            wait (100);
            bar.tick();
        }
        for (int i = 0; i < 5; ++i)
            usesBrowsed += std::max (0, usesOf (PresetUsage (s), ReanimaProcessor::factoryPresetName (i + 1)));
        // a preset kept and played
        p.applyFactoryPreset (9);
        bar.refresh();
        play (true);
        for (int k = 0; k < 20; ++k) { play (false); wait (25); bar.tick(); }
        usesPlayed = std::max (0, usesOf (PresetUsage (s), ReanimaProcessor::factoryPresetName (9)));
    }
    PresetBar::useSeconds = useSecondsBefore;
    if (hadKey)
        s.setValue (PresetUsage::key, saved);
    else
        s.removeValue (PresetUsage::key);
    s.saveIfNeeded();
    check (usesBrowsed == 0 && usesSilent == 0 && usesPlayed == 1,
           "FAVS: cuenta un uso el preset que se queda cargado y se toca; hojear con las flechas o dejarlo en silencio no cuenta",
           "hojeados " + juce::String (usesBrowsed) + ", en silencio " + juce::String (usesSilent) + ", tocado " + juce::String (usesPlayed));
}

//==============================================================================
// The telemetry against the DSP: an LFO's phase where the voice has it, whatever the size of the blocks.
void checkTelemetry (const juce::File& sampleFile)
{
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 2048);
    p.loadSampleNow (sampleFile);
    waitFor ([&] { return p.getSample() != nullptr && ! p.isLoading(); });
    p.engine.keySeeds.store (true);
    setValue (p, "lfo1Sync", 0.0f);
    setValue (p, "lfo1Retrig", 1.0f);
    setValue (p, "lfo1Shape", (float) P::Sine);
    setValue (p, "m1Src", (float) P::SrcLfo1);
    setValue (p, "m1Dst", (float) P::DstCutoff);
    setValue (p, "m1Amt", 0.5f);

    double worstPhase = 0.0, worstSlot = 0.0;
    juce::String detail;
    for (const float hz : { 0.05f, 2.0f, 29.0f })
    {
        setValue (p, "lfo1Rate", hz);
        const double rate = p.paramValue (P::Lfo1Rate);
        static const int sizes[] = { 64, 512, 2048, 128, 1000, 37 };
        juce::int64 done = 0;
        juce::AudioBuffer<float> b (2, 2048);
        for (int k = 0; k < 60; ++k)
        {
            const int n = sizes[k % 6];
            juce::MidiBuffer midi;
            if (k == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 57, 0.9f), 0);
            juce::AudioBuffer<float> view (b.getArrayOfWritePointers(), 2, n);
            p.processBlock (view, midi);
            done += n;
            LiveTelemetry::Frame f;
            if (p.engine.live.read (f) && f.voice != 0)
            {
                double expected = rate * (double) done / 48000.0;
                expected -= std::floor (expected);
                double err = f.lfoPhase[0] - expected;
                err -= std::round (err);
                worstPhase = std::max (worstPhase, std::abs (err));
                worstSlot = std::max (worstSlot, (double) std::abs (f.slot[0] - f.lfoValue[0] * 0.5f));
            }
        }
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        for (int k = 0; k < 200; ++k)
        {
            juce::AudioBuffer<float> view (b.getArrayOfWritePointers(), 2, 512);
            juce::MidiBuffer none;
            p.processBlock (view, k == 0 ? off : none);
        }
        detail << juce::String (hz, 2) << " Hz ";
    }
    check (worstPhase < 1.0e-4 && worstSlot < 1.0e-6, "Telemetría: la fase del LFO es la de la voz con bloques de 37 a 2048 muestras; la fila de la matriz = fuente × cantidad",
           detail + "error de fase máx. " + juce::String (worstPhase, 7) + " ciclos, fila " + juce::String (worstSlot, 8));

    // Automation and modulation of the rate: the rate drawn is the one the voice uses.
    setValue (p, "lfo1Rate", 1.0f);
    const double base = p.paramValue (P::Lfo1Rate);
    setValue (p, "m2Src", (float) P::SrcMacro1);
    setValue (p, "m2Dst", (float) P::DstLfo1Rate);
    setValue (p, "m2Amt", 0.5f);
    setValue (p, "macro1", 1.0f);
    juce::AudioBuffer<float> b (2, 512);
    juce::MidiBuffer on;
    on.addEvent (juce::MidiMessage::noteOn (1, 57, 0.9f), 0);
    p.processBlock (b, on);
    { juce::MidiBuffer none; p.processBlock (b, none); }
    LiveTelemetry::Frame f;
    p.engine.live.read (f);
    const double modulated = f.lfoRate[0];
    setValue (p, "m2Amt", 0.0f);
    setValue (p, "lfo1Rate", 6.0f);         // as automation would
    { juce::MidiBuffer none; p.processBlock (b, none); }
    { juce::MidiBuffer none; p.processBlock (b, none); }     // the rate's modulation is that of the block before
    p.engine.live.read (f);
    const double automated = f.lfoRate[0];
    check (std::abs (modulated - base * 4.0) < 1.0e-3 * base && std::abs (automated - p.paramValue (P::Lfo1Rate)) < 1.0e-3,
           "Telemetría: la velocidad que se dibuja sigue la automatización y la modulación de la matriz",
           "modulada " + juce::String (modulated, 3) + " Hz (esperado " + juce::String (base * 4.0, 3) + "), automatizada " + juce::String (automated, 3) + " Hz");

    // MIDI: bend, wheel, pressure.
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0);
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 0);
    midi.addEvent (juce::MidiMessage::channelPressureChange (1, 127), 0);
    p.processBlock (b, midi);
    p.engine.live.read (f);
    const float range = p.paramValue (P::BendRange), at = p.paramValue (P::AtAmount);
    check (std::abs (f.bend - range) < 0.01f && f.modWheel > 0.99f && std::abs (f.pressing - at) < 0.01f && f.vibratoDepth > 0.0f,
           "Telemetría: bend, rueda y presión del MIDI tal como los usa la nota",
           "bend " + juce::String (f.bend, 2) + " st, rueda " + juce::String (f.modWheel, 2) + ", presión " + juce::String (f.pressing, 2)
               + ", vibrato hasta " + juce::String (f.vibratoDepth, 2) + " st");
}

// The UI's phase between blocks: steady steps at 60 frames a second, whatever the size of the audio blocks (and with
// the audio callback a little late or early), and close to the real phase.
void checkClock()
{
    ReanimaProcessor p;
    juce::String detail;
    bool ok = true;
    juce::Random rng (7);
    for (const double hz : { 0.05, 1.0, 8.0 })
        for (const int block : { 64, 512, 2048, 4096 })
        {
            LiveClock clock (p.engine);
            const double blockMs = block * 1000.0 / 48000.0;
            double nextBlockEnd = blockMs, audioSeconds = 0.0;
            double worstErr = 0.0, sumSq = 0.0, sum = 0.0;
            int steps = 0;
            double last = 0.0;
            const double frameMs = 1000.0 / 60.0, start = 1000.0;
            for (int frame = 0; frame < 300; ++frame)
            {
                const double now = start + frame * frameMs;
                // the audio thread: every block that ended before this frame, stamped with a jitter of up to 1 ms
                while (start + nextBlockEnd <= now)
                {
                    audioSeconds = nextBlockEnd * 0.001;
                    LiveTelemetry::Frame f;
                    f.stampMs = start + nextBlockEnd + rng.nextDouble() * 1.0;
                    f.voice = 1;
                    f.noteOrder = 1;
                    const double ph = hz * audioSeconds;
                    f.lfoPhase[0] = (float) (ph - std::floor (ph));
                    f.lfoRate[0] = (float) hz;
                    p.engine.live.write (f);
                    nextBlockEnd += blockMs;
                }
                const auto& lf = clock.next (now);
                if (frame > 30)
                {
                    const double truth = hz * (now - start) * 0.001;
                    double err = lf.lfoCycles[0] - truth;
                    err -= std::round (err);
                    worstErr = std::max (worstErr, std::abs (err));
                    const double step = lf.lfoCycles[0] - last;
                    sum += step;
                    sumSq += step * step;
                    ++steps;
                }
                last = lf.lfoCycles[0];
            }
            const double mean = sum / steps, spread = std::sqrt (std::max (0.0, sumSq / steps - mean * mean));
            const double ideal = hz / 60.0;
            const double jitter = spread / ideal;
            // a block's own lateness (up to a block) is the most the shown phase may lag
            const bool good = worstErr < 0.02 + hz * blockMs * 0.001 && jitter < 0.08;
            ok = ok && good;
            if (block == 64 || block == 4096)
                detail << juce::String (hz, 2) << " Hz/" << block << ": desfase " << juce::String (worstErr * 360.0, 1) << " grados, irregularidad "
                       << juce::String (jitter * 100.0, 1) << " %" << (good ? "" : " (MAL)") << "; ";
        }
    check (ok, "Reloj de la interfaz: el movimiento es regular a 60 fps y sigue a la fase real con bloques de 64 a 4096", detail);
}

// The drawings on screen: what they show is what the telemetry says; they move only while it does.
void checkDrawings (const juce::File& sampleFile, const juce::File& out)
{
    ReanimaProcessor p;
    p.prepareToPlay (48000.0, 512);
    p.loadSampleNow (sampleFile);
    waitFor ([&] { return p.getSample() != nullptr && ! p.isLoading(); });
    setValue (p, "lfo1Rate", 1.5f);
    setValue (p, "m1Src", (float) P::SrcLfo1);
    setValue (p, "m1Dst", (float) P::DstCutoff);
    setValue (p, "m1Amt", 0.6f);
    setValue (p, "e2A", 200.0f);
    setValue (p, "e2D", 300.0f);
    setValue (p, "e2S", 0.4f);
    setValue (p, "e2R", 300.0f);
    setValue (p, "pitchEnvAmt", 12.0f);
    setValue (p, "pitchEnvTime", 400.0f);
    setValue (p, "ampR", 50.0f);        // notes end soon after their key goes up

    ReanimaEditor::offerWelcome = false;
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    editor->setSize (ReanimaEditor::designW, ReanimaEditor::designH);
    editor->setVisible (true);
    auto* e = dynamic_cast<ReanimaEditor*> (editor.get());
    auto* tabs = findChild<juce::TabbedComponent> (*editor);
    const auto shot = [&] (const juce::String& n)
    {
        const auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        auto file = out.getChildFile (n + ".png");
        file.deleteFile();
        juce::FileOutputStream os (file);
        juce::PNGImageFormat().writeImageToStream (img, os);
    };
    juce::AudioBuffer<float> b (2, 512);
    const auto block = [&] (juce::MidiBuffer m = {})
    {
        b.clear();
        p.processBlock (b, m);
        e->runLiveFrame();
    };

    tabs->setCurrentTabIndex (2);       // FILTRO · MOD
    wait (100);
    std::vector<LfoShape*> lfos;
    std::function<void (juce::Component&)> collect = [&] (juce::Component& c)
    {
        if (auto* l = dynamic_cast<LfoShape*> (&c))
            lfos.push_back (l);
        for (auto* child : c.getChildren())
            collect (*child);
    };
    collect (*editor);
    auto* env = findChild<EnvelopeShape> (*editor);
    auto* meters = findChild<ExpressionMeters> (*editor);

    // Every shape: the dot sits on the wave at the phase shown (Sine to Square), or on the real value (S&H, Deriva).
    bool onWave = lfos.size() == 3;
    juce::String shapes;
    for (const int shape : { P::Sine, P::Triangle, P::SawUp, P::SawDown, P::Square, P::SampleHold, P::Drift })
    {
        setValue (p, "lfo1Shape", (float) shape);
        juce::MidiBuffer on;
        on.addEvent (juce::MidiMessage::noteOn (1, 57, 0.9f), 0);
        block (on);
        for (int k = 0; k < 12; ++k)
            block();
        LiveTelemetry::Frame f;
        p.engine.live.read (f);
        auto* l = lfos.empty() ? nullptr : lfos[0];
        bool good = l != nullptr && l->dotShown() && ! l->dotDimmed();
        if (good)
        {
            const double c = l->cyclesShown();
            const float expected = shape == P::SampleHold || shape == P::Drift ? f.lfoValue[0]
                                                                                 : SynthEngine::lfoShapeValue (shape, c - std::floor (c), 0.0f);
            good = std::abs (l->valueShown() - expected) < 1.0e-4f;
        }
        onWave = onWave && good;
        shapes << (good ? "ok " : "MAL ");
        if (shape == P::Triangle)
            shot ("3_filtro_mod_vivo");
        juce::MidiBuffer offAll;
        offAll.addEvent (juce::MidiMessage::noteOff (1, 57), 0);
        block (offAll);
        for (int k = 0; k < 60; ++k)
            block();
    }
    check (onWave, "LFO en vivo: el punto está sobre la onda real en las 7 formas (fase y valor del DSP)", shapes);

    // With no note: the LFO dimmed at its free phase, the envelope's dot gone.
    for (int k = 0; k < 40; ++k)
        block();
    const bool silentOk = lfos[0]->dotShown() && lfos[0]->dotDimmed() && env != nullptr && ! env->dotShown();
    check (silentOk, "Sin notas: el LFO queda atenuado en su fase libre y la envolvente no muestra punto");

    // ENV 2: through attack, decay and release the dot only goes forwards.
    setValue (p, "lfo1Shape", (float) P::Sine);
    juce::MidiBuffer on;
    on.addEvent (juce::MidiMessage::noteOn (1, 57, 0.9f), 0);
    block (on);
    float lastX = -1.0f;
    bool forwards = true, seen = false;
    for (int k = 0; k < 120; ++k)
    {
        juce::MidiBuffer m;
        if (k == 70)
            m.addEvent (juce::MidiMessage::noteOff (1, 57), 0);
        block (m);
        if (env->dotShown())
        {
            seen = true;
            forwards = forwards && env->dotAt().x >= lastX - 0.5f;
            lastX = env->dotAt().x;
        }
    }
    check (seen && forwards, "ENV 2 en vivo: el punto recorre ataque, decay y release sin volver atrás", "x final " + juce::String (lastX, 1));

    // A chord: one dot per note (01-12-2026); held, the newest goes on along the held part (lit: S).
    for (int k = 0; k < 120; ++k)
        block();
    juce::MidiBuffer chord, chordOff;
    for (const int key : { 57, 60, 64 })
    {
        chord.addEvent (juce::MidiMessage::noteOn (1, key, 0.9f), 0);
        chordOff.addEvent (juce::MidiMessage::noteOff (1, key), 0);
    }
    block (chord);
    for (int k = 0; k < 60; ++k)
        block();
    const float heldX = env->dotAt().x;
    for (int k = 0; k < 60; ++k)
        block();
    check (env->dotsShown() == 3 && env->litStage() == 2 && env->dotAt().x > heldX + 0.5f,
           "ENV 2 en vivo: un punto por nota del acorde; sostenido, avanza por la parte sostenida",
           juce::String (env->dotsShown()) + " puntos, etapa " + juce::String (env->litStage()) + ", x " + juce::String (heldX, 1) + " -> " + juce::String (env->dotAt().x, 1));
    shot ("3b_env2_acorde");
    block (chordOff);
    for (int k = 0; k < 120; ++k)
        block();

    // Matrix (depth) and expression.
    block (on);
    for (int k = 0; k < 6; ++k)
        block();
    juce::MidiBuffer bend;
    bend.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0);
    bend.addEvent (juce::MidiMessage::controllerEvent (1, 1, 64), 0);
    block (bend);
    const auto shown = meters != nullptr ? meters->shown() : std::array<float, 4> {};
    check (meters != nullptr && std::abs (shown[0] - 1.0f) < 0.01f && std::abs (shown[1] - 64.0f / 127.0f) < 0.02f,
           "Expresión MIDI en vivo: bend y rueda tal como llegan", "bend " + juce::String (shown[0], 2) + ", rueda " + juce::String (shown[1], 2));
    tabs->setCurrentTabIndex (3);       // MATRIZ
    wait (50);
    block();
    LiveTelemetry::Frame f;
    p.engine.live.read (f);
    auto* row = findChild<MatrixRow> (*editor);
    const float expectedRow = f.lfoValue[0] * 0.6f;
    check (row != nullptr && std::abs (row->liveShown() - expectedRow) < 1.0e-4f, "Matriz en vivo: la fila muestra fuente × cantidad (la profundidad real)",
           juce::String (row != nullptr ? row->liveShown() : -9.0f, 3) + " / " + juce::String (expectedRow, 3));
    shot ("4_matriz_vivo");

    tabs->setCurrentTabIndex (1);       // EDICIÓN: the pitch envelope
    wait (50);
    block (on);
    block();
    auto* pitch = findChild<PitchEnvelopeShape> (*editor);
    check (pitch != nullptr && pitch->dotShown(), "Envolvente de pitch en vivo: punto en la nota que suena");
    shot ("2_edicion_vivo");

    tabs->setCurrentTabIndex (0);       // SAMPLE: the ADSR on the waveform
    wait (50);
    block (on);
    for (int k = 0; k < 8; ++k)
        block();
    auto* wave = findChild<WaveformView> (*editor);
    check (wave != nullptr && wave->playheads.envelopeDotShown(), "Envolvente de amplitud en vivo: punto sobre la curva naranja");
    shot ("1_sample_vivo");
    {
        juce::MidiBuffer chord, chordOff;
        for (const int key : { 60, 64 })
        {
            chord.addEvent (juce::MidiMessage::noteOn (1, key, 0.9f), 0);
            chordOff.addEvent (juce::MidiMessage::noteOff (1, key), 0);
        }
        block (chord);
        for (int k = 0; k < 8; ++k)
            block();
        check (wave != nullptr && wave->playheads.envelopeDots() >= 3, "Envolvente de amplitud en vivo: un punto por nota",
               juce::String (wave != nullptr ? wave->playheads.envelopeDots() : -1));
        shot ("1b_sample_acorde");
        block (chordOff);
    }

    // CPU: a frame of the drawings (reading, working out, painting those that changed) on FILTRO · MOD with a note
    // that moves everything.
    tabs->setCurrentTabIndex (2);
    wait (50);
    juce::Image canvas (juce::Image::ARGB, ReanimaEditor::designW, ReanimaEditor::designH, true);
    double paintMs = 0.0, parts[4] {};
    const int frames = 120;
    for (int k = 0; k < frames; ++k)
    {
        b.clear();
        juce::MidiBuffer none;
        p.processBlock (b, none);
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        e->runLiveFrame();
        const double t1 = juce::Time::getMillisecondCounterHiRes();
        for (auto* l : lfos)
        {
            juce::Graphics g (canvas);
            l->paintEntireComponent (g, false);
        }
        const double t2 = juce::Time::getMillisecondCounterHiRes();
        {
            juce::Graphics g (canvas);
            env->paintEntireComponent (g, false);
        }
        const double t3 = juce::Time::getMillisecondCounterHiRes();
        {
            juce::Graphics g (canvas);
            meters->paintEntireComponent (g, false);
        }
        const double t4 = juce::Time::getMillisecondCounterHiRes();
        paintMs += t4 - t0;
        parts[0] += t1 - t0; parts[1] += t2 - t1; parts[2] += t3 - t2; parts[3] += t4 - t3;
    }
    const double perFrame = paintMs / frames;
    double ownMs = 0.0, ownWorst = 0.0, ownCpuMs = 0.0, blockMs = 0.0;
    const int ownFrames = 360;      // 6 s of frames: the thread's clock counts in steps of 15.6 ms
    {
        // the same painting, each drawing into an image of its own size (as a window repaints just that part)
        std::vector<juce::Image> own;
        for (auto* l : lfos) own.emplace_back (juce::Image::ARGB, l->getWidth(), l->getHeight(), true);
        juce::Image envImage (juce::Image::ARGB, env->getWidth(), env->getHeight(), true), meterImage (juce::Image::ARGB, meters->getWidth(), meters->getHeight(), true);
        double textMs = 0.0, ownParts[4] {};
        const double cpu0 = threadCpuMs();
        for (int k = 0; k < ownFrames; ++k)
        {
            const double tBlock = juce::Time::getMillisecondCounterHiRes();
            b.clear();
            juce::MidiBuffer none;
            p.processBlock (b, none);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            blockMs += t0 - tBlock;
            e->runLiveFrame();
            const double ta = juce::Time::getMillisecondCounterHiRes();
            for (size_t i = 0; i < lfos.size(); ++i) { juce::Graphics g (own[i]); lfos[i]->paintEntireComponent (g, false); }
            const double tb = juce::Time::getMillisecondCounterHiRes();
            { juce::Graphics g (envImage); env->paintEntireComponent (g, false); }
            const double tc = juce::Time::getMillisecondCounterHiRes();
            { juce::Graphics g (meterImage); meters->paintEntireComponent (g, false); }
            ownMs += juce::Time::getMillisecondCounterHiRes() - t0;
            ownParts[0] += ta - t0; ownParts[1] += tb - ta; ownParts[2] += tc - tb; ownParts[3] += juce::Time::getMillisecondCounterHiRes() - tc;
            ownWorst = std::max (ownWorst, juce::Time::getMillisecondCounterHiRes() - t0);
            const double t1 = juce::Time::getMillisecondCounterHiRes();
            { juce::Graphics g (meterImage); g.setFont (Theme::font (10.0f)); g.drawFittedText ("+1.0 st", 0, 0, 40, 12, juce::Justification::centred, 1); }
            textMs += juce::Time::getMillisecondCounterHiRes() - t1;
        }
        // the thread's own time, the text included: taken off with its share of the wall clock
        const double cpuAll = threadCpuMs() - cpu0;
        const double wallAll = ownMs + textMs + blockMs;
        ownCpuMs = wallAll > 0.0 ? cpuAll * ownMs / wallAll : cpuAll;
        std::printf ("   (medida) pintando cada uno en su propia imagen: %.3f ms por fotograma de reloj, %.3f ms de procesador del hilo; un texto de 10 px: %.3f ms\n",
                     ownMs / ownFrames, ownCpuMs / ownFrames, textMs / ownFrames);
        std::printf ("   (medida) en su propia imagen: leer %.3f ms, 3 LFO %.3f ms, ENV 2 %.3f ms, Expresión %.3f ms\n",
                     ownParts[0] / ownFrames, ownParts[1] / ownFrames, ownParts[2] / ownFrames, ownParts[3] / ownFrames);
    }
    std::printf ("   (medida) la parte fija se volvió a dibujar: LFO 1 %d veces, Expresión %d veces en %d fotogramas\n",
                 lfos[0]->stillRenders(), meters->stillRenders(), frames);
    std::printf ("   (medida) por fotograma: leer y calcular %.3f ms, 3 LFO %.3f ms, ENV 2 %.3f ms, Expresión %.3f ms\n",
                 parts[0] / frames, parts[1] / frames, parts[2] / frames, parts[3] / frames);
    // the audio thread's share: one telemetry write per block
    LiveTelemetry::Frame big;
    const double w0 = juce::Time::getMillisecondCounterHiRes();
    for (int k = 0; k < 200000; ++k)
    {
        big.stampMs = k;
        p.engine.live.write (big);
    }
    const double writeNs = (juce::Time::getMillisecondCounterHiRes() - w0) * 1.0e6 / 200000.0;
    const double ownPerFrame = ownCpuMs / ownFrames;
    check (ownPerFrame < 2.0 && writeNs < 1000.0, "CPU: un fotograma de los gráficos en vivo y la escritura de la telemetría en el audio",
           juce::String (ownPerFrame, 2) + " ms de procesador por fotograma (reloj " + juce::String (ownMs / ownFrames, 2) + " ms, peor " + juce::String (ownWorst, 2)
               + " ms) con los 5 gráficos de FILTRO · MOD repintados enteros a 60 fps = " + juce::String (ownPerFrame * 6.0, 1) + " % de un núcleo del hilo de la interfaz; "
               + juce::String (perFrame, 2) + " ms sobre un lienzo de toda la ventana; " + juce::String (writeNs, 0) + " ns por bloque de audio");
    editor.reset();
}

// The sound with the drawings running is the sound without them (the telemetry only reads the voices).
void checkNoInterference (const juce::File& sampleFile)
{
    const auto render = [&] (bool withEditor)
    {
        ReanimaProcessor p;
        p.prepareToPlay (48000.0, 512);
        p.loadSampleNow (sampleFile);
        waitFor ([&] { return p.getSample() != nullptr && ! p.isLoading(); });
        p.engine.keySeeds.store (true);
        setValue (p, "m1Src", (float) P::SrcLfo1);
        setValue (p, "m1Dst", (float) P::DstCutoff);
        setValue (p, "m1Amt", 0.6f);
        std::unique_ptr<juce::AudioProcessorEditor> editor;
        if (withEditor)
        {
            ReanimaEditor::offerWelcome = false;
            editor.reset (p.createEditor());
            editor->setSize (ReanimaEditor::designW, ReanimaEditor::designH);
            editor->setVisible (true);
            if (auto* tabs = findChild<juce::TabbedComponent> (*editor))
                tabs->setCurrentTabIndex (2);
        }
        juce::AudioBuffer<float> all (2, 512 * 200), b (2, 512);
        for (int k = 0; k < 200; ++k)
        {
            juce::MidiBuffer m;
            if (k == 2)
                m.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
            if (k == 120)
                m.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            b.clear();
            p.processBlock (b, m);
            if (editor != nullptr)
                dynamic_cast<ReanimaEditor*> (editor.get())->runLiveFrame();
            for (int c = 0; c < 2; ++c)
                all.copyFrom (c, k * 512, b, c, 0, 512);
        }
        return all;
    };
    const auto a = render (false), b = render (true);
    float diff = 0.0f;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a.getNumSamples(); ++i)
            diff = std::max (diff, std::abs (a.getSample (c, i) - b.getSample (c, i)));
    check (diff == 0.0f && a.getMagnitude (0, a.getNumSamples()) > 0.01f, "El audio con los gráficos en vivo es idéntico bit a bit al de sin ellos",
           "diferencia máx. " + juce::String (diff, 9));
}
}
