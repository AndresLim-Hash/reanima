#include "SampleBrowser.h"
#include "PluginEditor.h"
#include "Look.h"
#include "KeyDetect.h"

namespace
{
juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }

juce::PropertiesFile& prefs() { return PresetBar::settingsFile(); }

juce::StringArray favouriteFolders()
{
    return juce::StringArray::fromTokens (prefs().getValue ("browserFavourites"), "|", "");
}

// "Live 12.4.5" -> 12.4.5 as a number that sorts (12004005)
long long liveVersion (const juce::String& name)
{
    const auto parts = juce::StringArray::fromTokens (name.fromFirstOccurrenceOf ("Live ", false, false), ".", "");
    long long v = 0;
    for (int i = 0; i < 3; ++i)
        v = v * 1000 + (i < parts.size() ? parts[i].getIntValue() : 0);
    return v;
}

juce::String sureText (Catalog::From from, float sure)
{
    if (from == Catalog::From::Unknown)
        return {};
    return Catalog::fromText (from) + (from == Catalog::From::Metadata ? juce::String() : u8 (" · ") + juce::String (juce::roundToInt (sure * 100.0f)) + " %");
}

// An estimate (the analysis at its medium level) ends in "?": it is never shown as if it were sure (01-12-2026).
juce::String keyText (const Catalog::Entry& e)
{
    if (e.keyRoot < 0)
        return {};
    return u8 (KeyDetect::noteName (e.keyRoot)) + (e.keyMinor ? "m" : "") + (e.keyLevel == 2 ? "?" : "");
}

juce::String noteCellText (const Catalog::Entry& e)
{
    const auto note = Catalog::noteText (e.noteClass, e.noteMidi);
    return note.isEmpty() ? note : note + (e.noteLevel == 2 ? "?" : "");
}

// "análisis · alta (82 % medido)"
juce::String levelSureText (Catalog::From from, float sure, int level)
{
    if (from != Catalog::From::Analysis)
        return sureText (from, sure);
    return Catalog::fromText (from) + u8 (" · ") + Catalog::levelText (level) + (level >= 2 ? u8 (" (") + juce::String (juce::roundToInt (sure * 100.0f)) + u8 (" % medido)") : juce::String())
         + (level == 2 ? u8 (" · estimación") : juce::String());
}

juce::String lengthText (double seconds)
{
    if (seconds <= 0.0)
        return {};
    if (seconds < 60.0)
        return juce::String (seconds, seconds < 10.0 ? 2 : 1) + " s";
    return juce::String ((int) seconds / 60) + ":" + juce::String ((int) seconds % 60).paddedLeft ('0', 2);
}
}

//==============================================================================
juce::File SampleBrowser::newestLiveLibraryCfg()
{
   #if JUCE_WINDOWS
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Ableton");
   #elif JUCE_MAC
    const auto base = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Preferences/Ableton");
   #else
    const juce::File base;
   #endif
    juce::File best;
    long long bestVersion = -1;
    for (const auto& dir : base.findChildFiles (juce::File::findDirectories, false, "Live *"))
    {
        auto cfg = dir.getChildFile ("Preferences").getChildFile ("Library.cfg");
        if (! cfg.existsAsFile())
            cfg = dir.getChildFile ("Library.cfg");
        if (cfg.existsAsFile() && liveVersion (dir.getFileName()) > bestVersion)
        {
            bestVersion = liveVersion (dir.getFileName());
            best = cfg;
        }
    }
    return best;
}

// From Library.cfg: where Live puts what it downloads from its Splice tab (the User Library's Samples/Splice, or a
// folder of the user's choosing), the User Library, and the folders the user added to Live's browser (Places).
std::vector<SampleBrowser::Source> SampleBrowser::liveSources (const juce::File& cfg)
{
    auto out = liveFolders (cfg);
    out.erase (std::remove_if (out.begin(), out.end(), [] (const Source& s) { return ! s.folder.isDirectory(); }), out.end());
    return out;
}

// (whether they are there or not: no disk is asked but the one with the settings)
std::vector<SampleBrowser::Source> SampleBrowser::liveFolders (const juce::File& cfg)
{
    std::vector<Source> out;
    const auto xml = juce::XmlDocument::parse (cfg);
    if (xml == nullptr)
        return out;
    juce::File userLibrary;
    juce::String spliceMode, splicePath;
    std::vector<Source> places;
    std::function<void (const juce::XmlElement&)> walk = [&] (const juce::XmlElement& e)
    {
        if (e.hasTagName ("UserLibrary") && userLibrary == juce::File())
        {
            // the library is the folder ProjectName inside ProjectPath (28-12-2026: ProjectPath alone was taken, one folder too high,
            // and Splice's downloads were looked for where they are not)
            if (const auto* project = e.getChildByName ("LibraryProject"))
            {
                const auto value = [project] (const char* tag) { const auto* v = project->getChildByName (tag); return v != nullptr ? v->getStringAttribute ("Value") : juce::String(); };
                if (const auto path = value ("ProjectPath"); path.isNotEmpty())
                    userLibrary = value ("ProjectName").isNotEmpty() ? juce::File (path).getChildFile (value ("ProjectName")) : juce::File (path);
            }
        }
        else if (e.hasTagName ("SpliceDownloadFolderModeMember"))
            spliceMode = e.getStringAttribute ("Value");
        else if (e.hasTagName ("CustomSpliceDownloadPathMember"))
            splicePath = e.getStringAttribute ("Value");
        else if (e.hasTagName ("UserFolderInfo"))
            places.push_back ({ e.getStringAttribute ("DisplayName"), juce::File (e.getStringAttribute ("Path").replaceCharacter ('\\', '/')) });
        for (auto* child : e.getChildIterator())
            walk (*child);
    };
    walk (*xml);
    const auto spliceDownloads = spliceMode == "Custom" && splicePath.isNotEmpty() ? juce::File (splicePath)
                                                                                  : userLibrary.getChildFile ("Samples").getChildFile ("Splice");
    if (spliceDownloads != juce::File())
        out.push_back ({ u8 ("Splice (descargas de Live)"), spliceDownloads });
    for (auto& p : places)
        if (p.folder != juce::File())
        {
            if (p.name.isEmpty())
                p.name = p.folder.getFileName();
            out.push_back (p);
        }
    if (userLibrary != juce::File())
        out.push_back ({ "User Library", userLibrary });
    return out;
}

//==============================================================================
SampleBrowser::SampleBrowser (ReanimaProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true);
    // Kept by the plug-in from now on: closing the window waits neither for the file being analysed nor for a network drive (EXP-06)
    proc.browserKeeps = std::make_shared<std::pair<juce::SharedResourcePointer<Catalog::Catalogue>, juce::SharedResourcePointer<DiskThreads>>>();
    listen = prefs().getBoolValue ("browserListen", true);
    catalogue->addChangeListener (this);

    sourceList.setModel (&sourceModel);
    sourceList.setRowHeight (36);
    sourceList.setColour (juce::ListBox::backgroundColourId, Theme::well);
    addAndMakeVisible (sourceList);

    fileList.setModel (this);
    fileList.setRowHeight (22);
    fileList.setColour (juce::ListBox::backgroundColourId, Theme::well);
    fileList.setWantsKeyboardFocus (true);
    auto& header = fileList.getHeader();
    header.addColumn ("Nombre", ColName, 260, 120, 900);
    header.addColumn ("Familia", ColInstrument, 84, 60, 160);
    header.addColumn ("Etiquetas", ColTags, 150, 60, 400);
    header.addColumn ("Tipo", ColKind, 76, 50, 140);
    header.addColumn (u8 ("Nota / tono"), ColNote, 78, 50, 140);
    header.addColumn ("BPM", ColBpm, 54, 40, 90);
    header.addColumn (u8 ("Duración"), ColLength, 62, 46, 100);
    header.addColumn ("Lugar", ColPlace, 140, 60, 600);
    header.setColour (juce::TableHeaderComponent::backgroundColourId, Theme::panel);
    header.setColour (juce::TableHeaderComponent::textColourId, Theme::text);
    header.setColour (juce::TableHeaderComponent::outlineColourId, Theme::panelEdge);
    header.setSortColumnId (ColName, true);
    addAndMakeVisible (fileList);

    upButton.setTooltip (u8 ("Sube a la carpeta de arriba."));
    upButton.onClick = [this] { if (folder.getParentDirectory() != folder && folder != root) openFolder (folder.getParentDirectory()); };
    addAndMakeVisible (upButton);

    search.setTextToShowWhenEmpty (u8 ("Buscar: nombre, carpeta o etiqueta (kick, bajo, house...)"), Theme::dim);
    search.setTooltip (u8 ("Cada palabra que es una etiqueta (en inglés o en español: «bass» o «bajo», «hi hat», «deep house») pide esa etiqueta; "
                           "cualquier otra palabra tiene que estar entera en el nombre o en las carpetas (no dentro de otra: «hat» ya no encuentra «what»). "
                           "Busca en todas las bibliotecas salvo que elijas otra cosa en el primer filtro."));
    addAndMakeVisible (tagBar);
    search.setFont (Theme::font (13.0f));
    search.onTextChange = [this] { searchCountdown = 9; byRelevance = true; };     // 0.3 s after the last key
    search.onReturnKey = [this] { searchCountdown = 1; };
    addAndMakeVisible (search);

    listenButton.setButtonText (u8 ("Escuchar"));
    listenButton.setTooltip (u8 ("Al seleccionar un archivo, se oye tal cual (sus primeros 15 s, al volumen de la barra de al lado), sin cambiar el sample cargado. "
                                 "La flecha derecha lo vuelve a oír desde el principio. Doble clic o Intro lo carga."));
    listenButton.setClickingTogglesState (true);
    listenButton.setToggleState (listen, juce::dontSendNotification);
    listenButton.onClick = [this]
    {
        listen = listenButton.getToggleState();
        prefs().setValue ("browserListen", listen);
        if (! listen)
            proc.stopPreview();
    };
    addAndMakeVisible (listenButton);

    // 17-12-2026: the preview's volume (the user asked for one, well in sight): -48 dB to +6 dB, silence at the left end
    volumeLabel.setText (u8 ("Volumen"), juce::dontSendNotification);
    volumeLabel.setFont (Theme::font (15.0f, true));
    volumeLabel.setColour (juce::Label::textColourId, Theme::text);
    volumeLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (volumeLabel);
    volumeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    volumeSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, 22);
    volumeSlider.setRange (0.0, 1.0, 0.0);
    volumeSlider.setColour (juce::Slider::trackColourId, Theme::accent);
    volumeSlider.textFromValueFunction = [] (double v)
    {
        const float db = volumeDb (v);
        return db <= -99.0f ? juce::String::fromUTF8 ("Silencio") : juce::String (db, 1) + " dB";
    };
    volumeSlider.valueFromTextFunction = [] (const juce::String& t)
    {
        const auto db = juce::jlimit (-48.0, 6.0, t.retainCharacters ("-0123456789.,").replaceCharacter (',', '.').getDoubleValue());
        return t.containsIgnoreCase ("sil") ? 0.0 : (db + 48.0) / 54.0;
    };
    const double defaultPosition = 42.0 / 54.0;      // -6 dB, the level the preview always had
    volumeSlider.setDoubleClickReturnValue (true, defaultPosition);
    volumeSlider.setValue (juce::jlimit (0.0, 1.0, prefs().getDoubleValue ("browserPreviewVolume", defaultPosition)), juce::dontSendNotification);
    volumeSlider.setTooltip (u8 ("Volumen de la preescucha: lo fuerte que se oye cada archivo al seleccionarlo, de silencio a +6 dB "
                                 "(doble clic: -6 dB). Solo cambia la preescucha, no el sample cargado ni la salida de Reanima. Se recuerda en todos los proyectos."));
    volumeSlider.onValueChange = [this] { proc.setPreviewVolumeDb (volumeDb (volumeSlider.getValue())); };
    // written once per movement: each value put in the settings goes to the disk at once (SharedSettings)
    volumeSlider.onDragEnd = [this] { prefs().setValue ("browserPreviewVolume", volumeSlider.getValue()); };
    proc.setPreviewVolumeDb (volumeDb (volumeSlider.getValue()));
    addAndMakeVisible (volumeSlider);

    closeButton.onClick = [this] { proc.stopPreview(); if (onClose) onClose(); };
    addAndMakeVisible (closeButton);

    latestButton.setButtonText (u8 ("Cargar el último de Splice"));
    latestButton.setTooltip (u8 ("Carga el sample más reciente de tus carpetas de Splice (lo último que has descargado desde la pestaña "
                                 "Splice de Live o desde la app de Splice), sin buscarlo."));
    latestButton.onClick = [this] { loadLatestSplice(); };
    addAndMakeVisible (latestButton);

    rescanButton.setButtonText (u8 ("Reescanear"));
    rescanButton.setTooltip (u8 ("Vuelve a leer las carpetas de esta biblioteca: archivos nuevos, cambiados, borrados o movidos. "
                                 "Lo ya analizado no se repite. Tus archivos no se tocan."));
    rescanButton.onClick = [this] { catalogue->rescan (libraryOfSource (currentSource)); };
    addAndMakeVisible (rescanButton);

    errorsButton.setTooltip (u8 ("Los archivos de esta biblioteca que no se pudieron leer o analizar, y por qué."));
    errorsButton.setClickingTogglesState (true);
    errorsButton.onClick = [this] { showingErrors = errorsButton.getToggleState(); refreshRows(); };
    addAndMakeVisible (errorsButton);

    for (auto* l : { &pathLabel, &status })
    {
        l->setFont (Theme::font (12.0f));
        l->setColour (juce::Label::textColourId, Theme::dim);
        l->setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (*l);
    }

    // the filters
    filterTitle.setText (u8 ("FILTROS"), juce::dontSendNotification);
    filterTitle.setFont (Theme::caps (11.5f));
    filterTitle.setColour (juce::Label::textColourId, Theme::text);
    addAndMakeVisible (filterTitle);
    const auto combo = [this] (juce::ComboBox& c, const juce::StringArray& items, const char* tip)
    {
        c.addItemList (items, 1);
        c.setSelectedItemIndex (0, juce::dontSendNotification);
        c.setTooltip (u8 (tip));
        c.onChange = [this] { refreshCountdown = 1; };
        addAndMakeVisible (c);
    };
    combo (scopeBox, { "En esta carpeta", "En esta biblioteca", "En todas las bibliotecas" },
           "Dónde buscan los filtros y el texto: la carpeta abierta (con sus subcarpetas), su biblioteca entera o todas (lo normal).");
    scopeBox.setSelectedItemIndex (ScopeAll, juce::dontSendNotification);      // 13-12-2026: everywhere, unless asked
    combo (harmonyBox, { "Notas y acordes", "Solo notas", "Solo acordes" }, "Nota sola o acorde (del nombre, o estimado del sonido).");
    {
        juce::StringArray roots { "Cualquier tono" };
        for (int k = 0; k < 12; ++k)
            roots.add (u8 (KeyDetect::noteName (k)));
        combo (keyRootBox, roots, "Tonalidad o nota: la tónica de la tonalidad, o la nota de un sonido de una sola nota (con «Mayor o menor»). "
                                  "Del nombre, los metadatos o el análisis; las estimaciones según «Fiabilidad».");
    }
    combo (keyModeBox, { "Mayor o menor", "Mayor", "Menor" }, "Mayor o menor.");
    combo (soundBox, { "Tonal o percusivo", "Tonal", "Percusivo" }, "Tonal (tiene nota o tonalidad) o percusivo (golpes, ruido), según el análisis.");
    combo (reliabilityBox, { "Solo datos seguros", "Seguros y estimaciones", "Solo estimaciones" },
           "Nota, acorde y tonalidad: «seguros» son los de los metadatos, el nombre o el análisis cuando es fiable (nivel alto); "
           "las estimaciones (nivel medio, con «?») solo entran si las pides. Así una búsqueda por tonalidad no se llena de resultados dudosos.");
    for (auto* b : { &instrumentButton, &kindButton })
    {
        b->onClick = [this, b] { showFilterMenu (b == &instrumentButton); };
        addAndMakeVisible (*b);
    }
    instrumentButton.setTooltip (u8 ("Familia (piano, bajo, batería...): la de sus etiquetas (palabras enteras del nombre, o una carpeta que es solo "
                                     "una categoría como «Kicks»). Puedes elegir varias."));
    for (int c = 0; c < Tags::NumCategories; ++c)
    {
        auto& b = tagButtons[c];
        b.onClick = [this, c] { showTagFilterMenu ((Tags::Category) c, tagButtons[c]); };
        addAndMakeVisible (b);
    }
    tagButtons[Tags::Instrument].setTooltip (u8 ("Instrumento concreto (kick, snare, 808, pluck, pad...): sus etiquetas. Varios: cualquiera de ellos."));
    tagButtons[Tags::Type].setTooltip (u8 ("One-shot, loop o fill, por sus etiquetas. Varios: cualquiera de ellos."));
    tagButtons[Tags::Genre].setTooltip (u8 ("Género (house, techno, hip hop, lo-fi...): del nombre o de una carpeta que solo dice el género. Varios: cualquiera."));
    tagButtons[Tags::Character].setTooltip (u8 ("Carácter (dark, warm, punchy, reversed...): solo del nombre del archivo. Varios: cualquiera."));
    kindButton.setTooltip (u8 ("Tipo: one-shot, loop, textura, ambiente, drone o frase. Puedes elegir varios."));
    bpmLabel.setText ("BPM", juce::dontSendNotification);
    keyLabel.setText ("Tonalidad", juce::dontSendNotification);
    for (auto* l : { &bpmLabel, &keyLabel })
    {
        l->setFont (Theme::font (12.0f));
        l->setColour (juce::Label::textColourId, Theme::dim);
        addAndMakeVisible (*l);
    }
    for (auto* ed : { &bpmMin, &bpmMax })
    {
        ed->setInputRestrictions (5, "0123456789.");
        ed->setFont (Theme::font (13.0f));
        ed->setJustification (juce::Justification::centred);
        ed->onTextChange = [this] { refreshCountdown = 9; };
        addAndMakeVisible (*ed);
    }
    bpmMin.setTextToShowWhenEmpty (u8 ("desde"), Theme::dim);
    bpmMax.setTextToShowWhenEmpty (u8 ("hasta"), Theme::dim);
    bpmMin.setTooltip (u8 ("Tempo: escribe 120 en los dos para «loops a 120 BPM» (±0.5). Vacío: cualquiera."));
    bpmMax.setTooltip (bpmMin.getTooltip());
    halfDoubleToggle.setButtonText (u8 ("también ½× y 2×"));
    halfDoubleToggle.setTooltip (u8 ("Cuenta también los loops a la mitad o al doble de ese tempo (60 o 240 para 120)."));
    duplicatesToggle.setButtonText (u8 ("Solo duplicados"));
    duplicatesToggle.setTooltip (u8 ("El mismo audio en más de un sitio (reconocido por su contenido, aunque cambie el nombre). No se borra nada."));
    for (auto* t : { &halfDoubleToggle, &duplicatesToggle })
    {
        t->setColour (juce::ToggleButton::textColourId, Theme::text);
        t->onClick = [this] { refreshCountdown = 1; };
        addAndMakeVisible (*t);
    }
    clearButton.setButtonText (u8 ("Quitar filtros"));
    clearButton.onClick = [this] { clearFilters(); };
    addAndMakeVisible (clearButton);
    updateFilterButtons();

    rebuildSources();
    startTimerHz (30);
}

SampleBrowser::~SampleBrowser()
{
    catalogue->removeChangeListener (this);
    if (activeInCatalogue)
        catalogue->setActive (false);
    cancel->store (true);
    closing->store (true);
    searchNow->store (-1);
    pool.finish();
    proc.stopPreview();
}

int SampleBrowser::libraryOfSource (int index) const
{
    if (index < 0 || index >= (int) sources.size() || sources[(size_t) index].recent)
        return -1;
    return catalogue->libraryIndex (sources[(size_t) index].folder);
}

// (without asking whether they are there: whoever looks in them does it off the thread of the windows)
std::vector<juce::File> SampleBrowser::libraryFolders()
{
    std::vector<juce::File> out;
    for (const auto& s : liveFolders (newestLiveLibraryCfg()))
        out.push_back (s.folder);
    for (const auto& f : favouriteFolders())
        if (f.isNotEmpty())
            out.push_back (juce::File (f));
    return out;
}

void SampleBrowser::askDisk (const juce::File& where, std::function<void()> question, std::function<void()> answer, int ms)
{
    struct State { juce::WaitableEvent done; std::atomic<bool> taken { false }; };
    auto state = std::make_shared<State>();
    juce::Component::SafePointer<SampleBrowser> self (this);
    disks->ask (where, [self, state, question = std::move (question), answer]
    {
        question();
        state->done.signal();
        juce::MessageManager::callAsync ([self, state, answer]
        {
            if (! state->taken.exchange (true) && self != nullptr)
                answer();
        });
    });
    if (ms > 0 && state->done.wait (ms) && ! state->taken.exchange (true))
        answer();
}

// The folders there may be are asked for, each to its disk, and the list is made with those that answer: all of them at once but for
// a disk that takes long (a network drive switched off), whose folders come in when it does.
void SampleBrowser::rebuildSources()
{
    juce::StringArray folders;
    for (const auto& s : liveFolders (newestLiveLibraryCfg()))
        folders.addIfNotAlreadyThere (s.folder.getFullPathName());
    folders.addArray (favouriteFolders());
    folders.removeDuplicates (false);
    folders.removeEmptyStrings();
    notAnswered = folders;
    struct Answers { juce::CriticalSection guard; std::map<juce::String, bool> there; juce::WaitableEvent one; };
    auto answers = std::make_shared<Answers>();
    juce::Component::SafePointer<SampleBrowser> self (this);
    for (const auto& path : folders)
        disks->ask (juce::File (path), [self, answers, path]
        {
            const bool there = juce::File (path).isDirectory();
            {
                const juce::ScopedLock sl (answers->guard);
                answers->there[path] = there;
            }
            answers->one.signal();
            juce::MessageManager::callAsync ([self, path, there]
            {
                if (self == nullptr || ! self->notAnswered.contains (path))
                    return;                                 // (it answered in time)
                self->notAnswered.removeString (path);
                const auto before = self->thereNow.find (path);
                const bool changed = before == self->thereNow.end() ? there : before->second != there;
                self->thereNow[path] = there;
                if (changed)
                    self->buildSources();
            });
        });
    const auto until = juce::Time::getMillisecondCounter() + 200u;
    for (;;)
    {
        {
            const juce::ScopedLock sl (answers->guard);
            if ((int) answers->there.size() >= folders.size())
                break;
        }
        const auto now = juce::Time::getMillisecondCounter();
        if (now >= until)
            break;
        answers->one.wait ((int) (until - now));
    }
    {
        const juce::ScopedLock sl (answers->guard);
        for (const auto& [path, there] : answers->there)
        {
            thereNow[path] = there;
            notAnswered.removeString (path);
        }
    }
    buildSources();
    if (! notAnswered.isEmpty())
        status.setText (u8 ("No contesta todavía: ") + notAnswered.joinIntoString (", "), juce::dontSendNotification);
}

void SampleBrowser::buildSources()
{
    const auto isThere = [this] (const juce::File& f) { const auto it = thereNow.find (f.getFullPathName()); return it != thereNow.end() && it->second; };
    // The one open is the same folder afterwards, wherever it falls in the list, or none (27-12-2026: with one gone, its old
    // place was read past the end of the list).
    const bool wasOpen = currentSource >= 0 && currentSource < (int) sources.size();
    const bool openRecent = wasOpen && sources[(size_t) currentSource].recent;
    const auto openFolderWas = wasOpen ? sources[(size_t) currentSource].folder : juce::File();
    currentSource = -1;
    sources.clear();
    for (const auto& s : liveFolders (newestLiveLibraryCfg()))
        if (isThere (s.folder))
            sources.push_back (s);
    // Splice first (what it is for), then its most recent files, then the rest of Live's folders.
    const auto isSplice = [] (const Source& s) { return s.name.containsIgnoreCase ("splice") || s.folder.getFullPathName().containsIgnoreCase ("splice"); };
    const auto firstOther = std::stable_partition (sources.begin(), sources.end(), isSplice);
    if (firstOther != sources.begin())
        sources.insert (firstOther, { u8 ("Recientes de Splice"), {}, false, true });
    for (const auto& f : favouriteFolders())
        if (isThere (juce::File (f)))
            sources.push_back ({ juce::File (f).getFileName(), juce::File (f), true });
    // Every folder is a library of the catalogue (Live's too: the user's choice, 30-11-2026).
    for (const auto& s : sources)
        if (! s.recent)
            catalogue->addLibrary (s.folder, s.name, ! s.favourite);
    for (int i = 0; i < (int) sources.size() && wasOpen && currentSource < 0; ++i)
        if (sources[(size_t) i].recent == openRecent && (openRecent || sources[(size_t) i].folder == openFolderWas))
            currentSource = i;
    sourceList.updateContent();
    if (currentSource >= 0)
        sourceList.selectRow (currentSource, true, true);
    sourceList.repaint();
    latestButton.setEnabled (! spliceRoots().empty());
    // it opens on the newest of Splice when there is a Splice folder (what it is mostly for), else on the first source
    if (currentSource < 0 && ! sources.empty())
    {
        int first = 0;
        for (int i = 0; i < (int) sources.size(); ++i)
            if (sources[(size_t) i].recent)
                first = i;
        openSource (first);
    }
}

std::vector<juce::File> SampleBrowser::spliceRoots() const
{
    std::vector<juce::File> roots;
    for (const auto& s : sources)
        if (! s.recent && (s.name.containsIgnoreCase ("splice") || s.folder.getFullPathName().containsIgnoreCase ("splice")))
            roots.push_back (s.folder);
    return roots;
}

void SampleBrowser::loadLatestSplice()
{
    const auto roots = spliceRoots();
    if (roots.empty())
        return;
    status.setText (u8 ("Buscando el último de Splice..."), juce::dontSendNotification);
    juce::Component::SafePointer<SampleBrowser> self (this);
    disks->ask (roots.front(), [self, roots, stop = closing]
    {
        juce::File newest;
        juce::Time when;
        for (const auto& r : roots)
            for (const auto& entry : juce::RangedDirectoryIterator (r, true, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles, juce::File::FollowSymlinks::noCycles))
            {
                if (stop->load())       // the window closed: nothing waits for the rest of the disk
                    return;
                if (SampleAnalysis::isAudioFile (entry.getFile()) && entry.getModificationTime() > when)
                {
                    when = entry.getModificationTime();
                    newest = entry.getFile();
                }
            }
        juce::MessageManager::callAsync ([self, newest]
        {
            if (self == nullptr)
                return;
            if (newest == juce::File())
            {
                self->status.setText (u8 ("No hay samples en tus carpetas de Splice."), juce::dontSendNotification);
                return;
            }
            self->proc.stopPreview();
            self->proc.loadSample (newest);
            self->loadedPath = newest.getFullPathName();
            self->status.setText (u8 ("Cargado: ") + newest.getFileName(), juce::dontSendNotification);
            self->fileList.repaint();
        });
    });
}

void SampleBrowser::visibilityChanged()
{
    const bool shown = isShowing() || isVisible();
    if (shown != activeInCatalogue)
    {
        activeInCatalogue = shown;
        catalogue->setActive (shown);       // the analysis runs only while a browser is open (the user's choice)
    }
    if (isVisible())
    {
        rebuildSources();       // Live's folders may have changed while it was closed
        if (refreshCountdown == 0)
            refreshCountdown = 1;       // and what the catalogue knows: nothing is refreshed while it is hidden (EXP-07)
        catalogue->refreshAll();     // and the files in them: new, changed, deleted, moved
        fileList.grabKeyboardFocus();
    }
    else
        proc.stopPreview();
}

void SampleBrowser::openSource (int index)
{
    if (index < 0 || index >= (int) sources.size())
        return;
    currentSource = index;
    sourceList.selectRow (index, true, true);
    showingErrors = false;
    errorsButton.setToggleState (false, juce::dontSendNotification);
    if (sources[(size_t) index].recent)
    {
        root = folder = juce::File();
        startRecent();
        return;
    }
    root = sources[(size_t) index].folder;
    openFolder (root);
}

void SampleBrowser::openFolder (const juce::File& f)
{
    folder = f;
    recentMode = false;
    refreshRows();
}

bool SampleBrowser::searching() const
{
    return filter.active() || showingErrors;
}

// What the filters and the text say now, and the rows again: the folder as it is (folders, then files, with what the
// catalogue knows of each), or what the filters find in the folder, its library or all of them.
void SampleBrowser::refreshRows (bool now)
{
    filter.text = search.getText().trim();
    scope = scopeBox.getSelectedItemIndex();
    filter.harmony = harmonyBox.getSelectedItemIndex();
    filter.keyRoot = keyRootBox.getSelectedItemIndex() - 1;
    filter.keyMode = keyModeBox.getSelectedItemIndex();
    filter.sound = soundBox.getSelectedItemIndex();
    filter.reliability = reliabilityBox.getSelectedItemIndex();
    filter.bpmMin = bpmMin.getText().getFloatValue();
    filter.bpmMax = bpmMax.getText().getFloatValue();
    if (filter.bpmMin > 0.0f && filter.bpmMax <= 0.0f)
        filter.bpmMax = filter.bpmMin;
    if (filter.bpmMax > 0.0f && filter.bpmMin <= 0.0f)
        filter.bpmMin = filter.bpmMax;
    filter.halfDouble = halfDoubleToggle.getToggleState();
    filter.duplicatesOnly = duplicatesToggle.getToggleState();
    filter.errorsOnly = showingErrors;
    updateFilterButtons();

    const int library = libraryOfSource (currentSource);
    if (recentMode && ! searching())
    {
        searchNow->store (-1);
        if (rowsAreResults)         // the last filter taken off: the recent files again, not what it had found (22-12-2026)
        {
            startRecent();
            return;
        }
        fillKnown (now);
        countTags();
        showRows();
        return;
    }
    if (! searching())
    {
        cancel->store (true);
        cancel = std::make_shared<std::atomic<bool>> (false);
        searchNow->store (-1);
        recentMode = false;
        listFolder();
        return;
    }
    auto f = filter;
    // the errors are those of the library shown, as their button says (22-12-2026: with "todas", those of all)
    f.library = scope == ScopeAll && ! (showingErrors && library >= 0) ? -1 : library;
    if (scope == ScopeFolder && library >= 0 && folder != root)
        f.folder = folder.getRelativePathFrom (root).replaceCharacter ('\\', '/');
    else
        f.folder.clear();
    if (f.library < 0 && scope != ScopeAll && ! recentMode)
        f.library = -2;      // a source with no library (Recientes): search them all
    if (f.library == -2)
        f.library = -1;
    constexpr int limit = 5000;
    // The search and the sorting go on a thread of their own (EXP-04 and NAV-01, 27-12-2026: with a large library each letter
    // typed, and each step of the analysis, held the host's windows); a newer one makes it give up.
    const int request = ++searchRequest;
    searchNow->store (request);
    const auto find = [library = catalogue.operator->(), f, order = orderNow(), asked = searchNow, request]
    {
        std::vector<Row> found;
        for (auto& e : library->query (f, limit, [&] { return asked->load() != request; }))
        {
            Row r;
            r.file = juce::File (e.path);
            r.known = true;
            r.entry = std::move (e);
            found.push_back (std::move (r));
        }
        sortRows (found, order, *library);
        return found;
    };
    if (now)
    {
        showSearch (find(), limit);
        return;
    }
    if (! rowsAreResults)           // (what was there is not what is asked for; the results of the search before stay meanwhile)
        status.setText (u8 ("Buscando..."), juce::dontSendNotification);
    juce::Component::SafePointer<SampleBrowser> self (this);
    searchRunning = true;
    pool.addJob ([self, find, asked = searchNow, request, limit]
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto found = std::make_shared<std::vector<Row>> (asked->load() == request ? find() : std::vector<Row>());
        const auto took = juce::Time::getMillisecondCounterHiRes() - t0;
        juce::MessageManager::callAsync ([self, found, asked, request, took, limit]
        {
            if (self == nullptr)
                return;
            if (request == self->searchRequest)
                self->searchRunning = false;
            if (asked->load() != request)
                return;
            self->searchMs = took;
            self->showSearch (std::move (*found), limit);
        });
    });
}

void SampleBrowser::showSearch (std::vector<Row> found, int limit)
{
    rows = std::move (found);
    folderListed = juce::File();
    rowsAreResults = true;
    countTags();
    pathLabel.setText (showingErrors ? u8 ("Archivos que no se pudieron analizar")
                                     : (scope == ScopeAll ? u8 ("Todas las bibliotecas")
                                                          : scope == ScopeLibrary || folder == root ? (currentSource >= 0 ? sources[(size_t) currentSource].name : juce::String())
                                                                                                     : folder.getRelativePathFrom (root.getParentDirectory())),
                       juce::dontSendNotification);
    status.setText (juce::String ((int) rows.size()) + ((int) rows.size() >= limit ? u8 (" (los primeros)") : juce::String()) + u8 (" encontrados"),
                    juce::dontSendNotification);
    upButton.setEnabled (! recentMode && folder != root);
    showRows();
}

// What is in the folder open, from its disk.
void SampleBrowser::listFolder()
{
    struct Listing { juce::Array<juce::File> folders, files; };
    auto listing = std::make_shared<Listing>();
    const int request = ++folderRequest;
    askDisk (folder, [listing, where = folder]
    {
        listing->folders = where.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false);
        for (const auto& f : where.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false))
            if (! f.getFileName().startsWith ("._") && SampleAnalysis::isAudioFile (f))
                listing->files.add (f);
    },
    [this, listing, request]
    {
        if (request == folderRequest && ! searching() && ! recentMode)
            showFolder (listing->folders, listing->files);
    });
    if (folderShown != request && folderListed != folder)       // it has not answered yet (read again, what it had stays meanwhile)
    {
        rows.clear();
        rowsAreResults = false;
        pathLabel.setText (folder.getRelativePathFrom (root.getParentDirectory()), juce::dontSendNotification);
        status.setText (u8 ("Leyendo la carpeta..."), juce::dontSendNotification);
        upButton.setEnabled (folder != root);
        showRows();
    }
}

void SampleBrowser::showFolder (const juce::Array<juce::File>& folders, const juce::Array<juce::File>& files)
{
    folderShown = folderRequest;
    folderListed = folder;
    rows.clear();
    rowsAreResults = false;
    for (const auto& d : folders)
        rows.push_back ({ d, true });
    std::sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.file.getFileName().compareNatural (b.file.getFileName()) < 0; });
    for (const auto& f : files)
        rows.push_back ({ f, false });
    sortRows (rows, orderNow(), *catalogue);
    pathLabel.setText (folder.getRelativePathFrom (root.getParentDirectory()), juce::dontSendNotification);
    status.setText (juce::String (files.size()) + u8 (" archivos de audio"), juce::dontSendNotification);
    upButton.setEnabled (folder != root);
    fillKnown();
    showRows();
}

// The selection stays on its file, wherever it falls now, or on none; nothing is heard for it (EXP-07, 27-12-2026: a file that moved
// in the list, with the analysis going on, played by itself, also with the browser closed).
void SampleBrowser::showRows()
{
    const juce::ScopedValueSetter<bool> set (refreshing, true);
    fileList.updateContent();
    int again = -1;
    for (int i = 0; i < (int) rows.size() && again < 0; ++i)
        if (! rows[(size_t) i].folder && rows[(size_t) i].file.getFullPathName() == selectedPath)
            again = i;
    if (again >= 0)
        fileList.selectRow (again, true, true);
    else
        fileList.deselectAllRows();
    fileList.repaint();
    repaint();
}

// What the catalogue knows of the rows of a folder (or of the recent files), looked up on the search's thread; it comes in a moment.
void SampleBrowser::fillKnown (bool now)
{
    if (knownRunning && ! now)
    {
        knownAgain = true;
        return;
    }
    const int library = libraryOfSource (currentSource);
    const bool ofFolder = ! recentMode && library >= 0;
    const auto rel = ofFolder && folder != root ? folder.getRelativePathFrom (root).replaceCharacter ('\\', '/') : juce::String();
    juce::StringArray paths;
    if (! ofFolder)
        for (const auto& r : rows)
            if (! r.folder)
                paths.add (r.file.getFullPathName());
    const auto look = [c = catalogue.operator->(), ofFolder, library, rel, paths]
    {
        return ofFolder ? c->inFolder (library, rel) : c->findAll (paths);
    };
    const auto put = [this] (const std::map<juce::String, Catalog::Entry>& known)
    {
        if (rowsAreResults)
            return;
        bool any = false;
        for (auto& r : rows)
            if (! r.folder)
            {
                const auto it = known.find (r.file.getFullPathName());
                any = any || r.known != (it != known.end());
                r.known = it != known.end();
                if (r.known)
                    r.entry = it->second;
            }
        if (any && ! recentMode)            // (the recent ones stay in the order of their dates)
            sortRows (rows, orderNow(), *catalogue);
        countTags();
        showRows();
    };
    if (now)
    {
        put (look());
        return;
    }
    const int request = ++knownRequest;
    knownRunning = true;
    juce::Component::SafePointer<SampleBrowser> self (this);
    const auto key = std::make_pair (folder.getFullPathName(), recentMode);
    pool.addJob ([self, look, put, request, key]
    {
        auto known = std::make_shared<std::map<juce::String, Catalog::Entry>> (look());
        juce::MessageManager::callAsync ([self, known, put, request, key]
        {
            if (self == nullptr || request != self->knownRequest)
                return;
            self->knownRunning = false;
            if (key == std::make_pair (self->folder.getFullPathName(), self->recentMode))
                put (*known);
            else
                self->knownAgain = true;
            if (std::exchange (self->knownAgain, false))
                self->fillKnown();
        });
    });
}

void SampleBrowser::sortRows (std::vector<Row>& r, Order order, const Catalog::Catalogue& c)
{
    // (the text of each cell once, not at each comparison)
    const bool byNumber = order.column == ColBpm || order.column == ColLength;
    std::vector<juce::String> keys (r.size());
    if (! byNumber)
        for (size_t i = 0; i < r.size(); ++i)
            keys[i] = cellText (r[i], order.column, c);
    std::vector<size_t> at (r.size());
    for (size_t i = 0; i < at.size(); ++i)
        at[i] = i;
    std::stable_sort (at.begin(), at.end(), [&] (size_t i, size_t j)
    {
        const auto &a = r[i], &b = r[j];
        if (a.folder != b.folder)
            return a.folder;            // folders first
        if (order.relevance && a.entry.relevance != b.entry.relevance)
            return a.entry.relevance > b.entry.relevance;      // a word in the name before one only in the folders
        if (byNumber)
        {
            const double x = order.column == ColBpm ? a.entry.bpm : a.entry.seconds, y = order.column == ColBpm ? b.entry.bpm : b.entry.seconds;
            if (x <= 0.0 || y <= 0.0)
                return x > 0.0 && y <= 0.0;         // the unknown last
            return order.forwards ? x < y : x > y;
        }
        if (keys[i].isEmpty() != keys[j].isEmpty())
            return keys[j].isEmpty();
        const int c = keys[i].compareNatural (keys[j]);
        return order.forwards ? c < 0 : c > 0;
    });
    std::vector<Row> out;
    out.reserve (r.size());
    for (const auto i : at)
        out.push_back (std::move (r[i]));
    r = std::move (out);
}

void SampleBrowser::sortOrderChanged (int column, bool forwards)
{
    sortColumn = column;
    sortForwards = forwards;
    byRelevance = false;
    if (searchRunning)              // (it would come in the order before)
        refreshRows();
    sortRows (rows, orderNow(), *catalogue);
    showRows();                     // the selection stays on its file (EXP-18: it stayed on the row, that is, on another one)
}

// The newest audio files of every Splice folder (Live's downloads, the Splice app's): the last 100 brought in.
void SampleBrowser::startRecent()
{
    cancel->store (true);
    auto stop = cancel = std::make_shared<std::atomic<bool>> (false);
    std::vector<juce::File> roots = spliceRoots();
    recentMode = true;
    folderListed = juce::File();
    rowsAreResults = false;
    rows.clear();
    showRows();
    pathLabel.setText (u8 ("Recientes de Splice"), juce::dontSendNotification);
    status.setText (u8 ("Buscando los más recientes..."), juce::dontSendNotification);
    upButton.setEnabled (false);
    juce::Component::SafePointer<SampleBrowser> self (this);
    if (roots.empty())
        roots.push_back ({});
    disks->ask (roots.front(), [self, stop, roots]      // on its disk's thread: neither a search nor closing the window waits for it
    {
        std::vector<std::pair<juce::Time, juce::File>> all;
        for (const auto& r : roots)
            for (const auto& entry : juce::RangedDirectoryIterator (r, true, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles, juce::File::FollowSymlinks::noCycles))
            {
                if (stop->load())
                    return;
                if (SampleAnalysis::isAudioFile (entry.getFile()))
                    all.push_back ({ entry.getModificationTime(), entry.getFile() });
            }
        std::sort (all.begin(), all.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
        if (all.size() > 100)
            all.resize (100);
        juce::MessageManager::callAsync ([self, stop, all]
        {
            if (self == nullptr || stop->load() || self->rowsAreResults)      // (a search made meanwhile stays)
                return;
            self->rows.clear();
            for (const auto& [when, f] : all)
                self->rows.push_back ({ f, false });
            self->status.setText (juce::String ((int) all.size()) + u8 (" más recientes"), juce::dontSendNotification);
            self->showRows();
            self->fillKnown();
        });
    });
}

void SampleBrowser::addFavourite()
{
    auto chooser = std::make_shared<juce::FileChooser> (u8 ("Añadir una carpeta de samples"), folder);
    juce::Component::SafePointer<SampleBrowser> self (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [self, chooser] (const juce::FileChooser& fc)
    {
        const auto dir = fc.getResult();
        if (self == nullptr || ! dir.isDirectory())
            return;
        auto list = favouriteFolders();
        list.addIfNotAlreadyThere (dir.getFullPathName());
        prefs().setValue ("browserFavourites", list.joinIntoString ("|"));
        self->rebuildSources();
        for (int i = 0; i < (int) self->sources.size(); ++i)
            if (self->sources[(size_t) i].favourite && self->sources[(size_t) i].folder == dir)
                self->openSource (i);
    });
}

void SampleBrowser::showSourceMenu (int index)
{
    if (index < 0 || index >= (int) sources.size() || sources[(size_t) index].recent)
        return;
    juce::PopupMenu menu;
    menu.addItem (2, u8 ("Reescanear esta biblioteca"));
    menu.addItem (3, u8 ("Ver los archivos con error"));
    if (sources[(size_t) index].favourite)
        menu.addItem (1, u8 ("Quitar de favoritas (y del catálogo)"));
    const auto which = sources[(size_t) index].folder;
    juce::Component::SafePointer<SampleBrowser> self (this);
    menu.showMenuAsync ({}, [self, which, index] (int r)
    {
        if (self == nullptr)
            return;
        if (r == 2)
            self->catalogue->rescan (self->libraryOfSource (index));
        else if (r == 3)
        {
            if (index != self->currentSource)
                self->openSource (index);       // the library the menu was opened on
            self->errorsButton.setToggleState (true, juce::dontSendNotification);
            self->showingErrors = true;
            self->refreshRows();
        }
        else if (r == 1)
        {
            auto list = favouriteFolders();
            list.removeString (which.getFullPathName());
            prefs().setValue ("browserFavourites", list.joinIntoString ("|"));
            self->catalogue->removeLibrary (which);
            self->currentSource = -1;
            self->rebuildSources();
        }
    });
}

// Instruments or kinds, several at once (a tick on each chosen).
void SampleBrowser::showFilterMenu (bool instruments)
{
    juce::PopupMenu menu;
    const int count = instruments ? Catalog::NumInstruments : Catalog::NumKinds;
    const auto bits = instruments ? filter.instruments : filter.kinds;
    menu.addItem (1000, u8 ("Cualquiera"), true, bits == 0);
    menu.addSeparator();
    for (int i = 0; i < count; ++i)
        menu.addItem (1 + i, u8 (instruments ? Catalog::instrumentName (i) : Catalog::kindName (i)), true, (bits & (1u << i)) != 0);
    juce::Component::SafePointer<SampleBrowser> self (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (instruments ? &instrumentButton : &kindButton), [self, instruments] (int r)
    {
        if (self == nullptr || r <= 0)
            return;
        auto& bits = instruments ? self->filter.instruments : self->filter.kinds;
        if (r == 1000)
            bits = 0;
        else
            bits ^= 1u << (r - 1);
        self->refreshRows();
    });
}

void SampleBrowser::updateFilterButtons()
{
    const auto chosen = [] (juce::uint32 bits, int count, const char* (*name) (int), const char* none)
    {
        juce::StringArray names;
        for (int i = 0; i < count; ++i)
            if ((bits & (1u << i)) != 0)
                names.add (u8 (name (i)));
        return names.isEmpty() ? u8 (none) : names.joinIntoString (", ");
    };
    instrumentButton.setButtonText (chosen (filter.instruments, Catalog::NumInstruments, Catalog::instrumentName, "Familia: cualquiera"));
    kindButton.setButtonText (chosen (filter.kinds, Catalog::NumKinds, Catalog::kindName, "Tipo: cualquiera"));
    for (int c = 0; c < Tags::NumCategories; ++c)
    {
        juce::String chosenTags = Tags::text (filter.anyOf[c]);
        static const char* none[] = { "Instrumento: cualq.", "One-shot / loop", "Género: cualquiera", "Carácter: cualquiera" };
        tagButtons[c].setButtonText (chosenTags.isEmpty() ? u8 (none[c]) : chosenTags);
    }
    const int library = libraryOfSource (currentSource);
    int failed = 0;
    if (library >= 0)
        for (const auto& l : { catalogue->libraries() })
            if (library < (int) l.size())
                failed = l[(size_t) library].failed;
    errorsButton.setButtonText (u8 ("Con error (") + juce::String (failed) + ")");
    errorsButton.setEnabled (failed > 0 || showingErrors);
    rescanButton.setEnabled (library >= 0);
}

void SampleBrowser::clearFilters()
{
    filter = {};
    search.clear();
    for (auto* c : { &harmonyBox, &keyRootBox, &keyModeBox, &soundBox, &reliabilityBox })
        c->setSelectedItemIndex (0, juce::dontSendNotification);
    bpmMin.clear();
    bpmMax.clear();
    halfDoubleToggle.setToggleState (false, juce::dontSendNotification);
    duplicatesToggle.setToggleState (false, juce::dontSendNotification);
    showingErrors = false;
    errorsButton.setToggleState (false, juce::dontSendNotification);
    if (recentMode)
        startRecent();
    else
        refreshRows();
}

//==============================================================================
// The ListBox also paints the empty rows under the last one (rows past getNumRows): they have nothing to draw. Before
// 29-11-2026 they read a source past the end of the list, whose name was whatever lay in memory there: the editor
// hung (or crashed) on opening the browser, in Ableton nearly every time.
void SampleBrowser::SourceModel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row > (int) owner.sources.size())
        return;
    const bool add = row == (int) owner.sources.size();
    if (selected && ! add)
    {
        g.setColour (Theme::accent.withAlpha (0.22f));
        g.fillRect (0, 0, width, height);
    }
    g.setFont (Theme::font (13.0f));
    if (add)
    {
        g.setColour (Theme::accent);
        g.drawText (u8 ("+ Añadir carpeta..."), 8, 0, width - 12, height, juce::Justification::centredLeft);
        return;
    }
    const auto& s = owner.sources[(size_t) row];
    g.setColour (s.name.containsIgnoreCase ("splice") ? Theme::good : Theme::text);
    g.drawText ((s.favourite ? u8 ("\xe2\x98\x85 ") : juce::String()) + s.name, 8, 2, width - 12, height / 2, juce::Justification::centredLeft, true);
    // its state in the catalogue
    juce::String state = s.recent ? u8 ("Lo último descargado") : juce::String();
    const int library = owner.libraryOfSource (row);
    if (library >= 0)
    {
        const auto libs = owner.catalogue->libraries();
        if (library < (int) libs.size())
            state = libs[(size_t) library].stateText();
    }
    g.setFont (Theme::font (11.0f));
    g.setColour (Theme::dim);
    g.drawText (state, 8, height / 2, width - 12, height / 2 - 2, juce::Justification::centredLeft, true);
}

juce::String SampleBrowser::SourceModel::getTooltipForRow (int row)
{
    const int library = owner.libraryOfSource (row);
    if (library < 0)
        return {};
    const auto libs = owner.catalogue->libraries();
    if (library >= (int) libs.size())
        return {};
    const auto& l = libs[(size_t) library];
    return l.root.getFullPathName() + "\n" + l.stateText() + u8 ("\nÚltima lectura: ") + juce::String (l.added) + u8 (" nuevos, ")
         + juce::String (l.changed) + u8 (" cambiados, ") + juce::String (l.removed) + u8 (" borrados, ") + juce::String (l.moved)
         + u8 (" movidos.\nClic derecho: reescanear, ver los errores") + (owner.sources[(size_t) row].favourite ? u8 (", quitar.") : juce::String ("."));
}

void SampleBrowser::SourceModel::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (row < 0 || row > (int) owner.sources.size())
        return;
    if (row == (int) owner.sources.size())
    {
        owner.addFavourite();
        return;
    }
    owner.openSource (row);
    if (e.mods.isPopupMenu())
        owner.showSourceMenu (row);
}

//==============================================================================
juce::String SampleBrowser::cellText (const Row& r, int column, const Catalog::Catalogue& known)
{
    if (column == ColName)
        return r.folder ? r.file.getFileName() : r.file.getFileNameWithoutExtension();
    if (r.folder || ! r.known)
        return column == ColPlace && ! r.folder ? r.file.getParentDirectory().getFileName() : juce::String();
    const auto& e = r.entry;
    switch (column)
    {
        case ColInstrument: return u8 (Catalog::instrumentName (e.instrument));
        case ColKind:
        {
            juce::StringArray parts;
            parts.add (u8 (Catalog::kindName (e.kind)));
            if (e.harmony == Catalog::Chord)
                parts.add (u8 ("acorde"));
            parts.removeEmptyStrings();
            return parts.joinIntoString (u8 (" · "));
        }
        case ColNote:
        {
            const auto note = noteCellText (e), key = keyText (e);
            if (note.isEmpty() && key.isEmpty() && e.harmony == Catalog::Chord && e.chordRoot >= 0)
                return Catalog::chordText (e) + (e.harmonyLevel == 2 ? "?" : "");
            if (note.isEmpty() && key.isEmpty() && e.tonalRoot >= 0)
                return "(" + Catalog::predominantText (e) + ")?";       // the predominant note: neither a key nor its note
            return note.isNotEmpty() && key.isNotEmpty() && e.kind != Catalog::Loop ? note + " / " + key : (note.isNotEmpty() && e.kind != Catalog::Loop ? note : key);
        }
        case ColBpm:        return e.bpm > 0.0f ? juce::String (e.bpm, std::abs (e.bpm - std::round (e.bpm)) < 0.05f ? 0 : 1) : juce::String();
        case ColLength:     return lengthText (e.seconds);
        case ColTags:       return Tags::text (e.tags);
        case ColPlace:
        {
            if (e.error.isNotEmpty())
                return e.error;
            juce::String lib;
            const auto libs = known.libraries();
            if (e.library >= 0 && e.library < (int) libs.size())
                lib = libs[(size_t) e.library].name;
            return lib + (e.folder.isNotEmpty() ? " / " + e.folder : juce::String());
        }
        default:            return {};
    }
}

void SampleBrowser::paintRowBackground (juce::Graphics& g, int row, int width, int height, bool selected)
{
    if (selected)
    {
        g.setColour (Theme::accent.withAlpha (0.25f));
        g.fillRect (0, 0, width, height);
    }
    else if (row % 2 == 1)
    {
        g.setColour (Theme::panel.withAlpha (0.35f));
        g.fillRect (0, 0, width, height);
    }
}

void SampleBrowser::paintCell (juce::Graphics& g, int row, int column, int width, int height, bool)
{
    if (row < 0 || row >= (int) rows.size())
        return;
    const auto& r = rows[(size_t) row];
    const bool loaded = ! r.folder && r.file.getFullPathName() == loadedPath;
    juce::String text = cellText (r, column);
    if (column == ColName && r.folder)
        text = u8 ("\xe2\x96\xb8 ") + text;
    g.setFont (Theme::font (column == ColName ? 13.0f : 12.0f));
    juce::Colour colour = r.folder ? Theme::accent : loaded ? Theme::good : column == ColName ? Theme::text : Theme::dim;
    if (column == ColPlace && r.known && r.entry.error.isNotEmpty())
        colour = Theme::accent2;
    // what is an estimate (or only from the folders) reads fainter than what was read or heard
    if (r.known && ! r.folder)
    {
        const auto from = column == ColInstrument ? r.entry.instFrom : column == ColKind ? r.entry.kindFrom
                        : column == ColBpm ? r.entry.bpmFrom : Catalog::From::Unknown;
        if (from == Catalog::From::Estimate)
            colour = colour.withMultipliedAlpha (0.6f);
        // the analysis's estimates of note, chord and key: another colour, apart from what is sure
        if (column == ColNote && text.endsWith ("?"))
            colour = Theme::warning.withMultipliedAlpha (0.75f);
    }
    g.setColour (colour);
    g.drawText (text, 6, 0, width - 8, height, column == ColBpm || column == ColLength ? juce::Justification::centredRight : juce::Justification::centredLeft, true);
    if (column == ColName && r.known && r.entry.duplicateOf >= 0)
    {
        g.setColour (Theme::accent2.withAlpha (0.8f));
        g.fillEllipse ((float) width - 9.0f, (float) height * 0.5f - 3.0f, 6.0f, 6.0f);
    }
}

juce::String SampleBrowser::getCellTooltip (int row, int column)
{
    if (row < 0 || row >= (int) rows.size() || rows[(size_t) row].folder)
        return {};
    const auto& r = rows[(size_t) row];
    if (! r.known)
        return r.file.getFullPathName() + u8 ("\n(aún no está en el catálogo)");
    const auto& e = r.entry;
    switch (column)
    {
        case ColInstrument: return e.instrument >= 0 ? sureText (e.instFrom, e.instSure) + (e.instWord.isNotEmpty() ? u8 (" («") + e.instWord + u8 ("»)") : juce::String())
                                                     : u8 ("desconocida: ninguna etiqueta dice su familia");
        case ColTags:       return (e.tags.any() ? Tags::text (e.tags) : u8 ("Sin etiquetas: nada en su nombre ni en sus carpetas lo dice con seguridad"))
                                 + (e.tagsEdited ? u8 ("\n(corregidas por ti)") : juce::String()) + u8 ("\nClic derecho: añadir o quitar etiquetas");
        case ColKind:       return e.kind >= 0 ? sureText (e.kindFrom, e.kindSure) : u8 ("desconocido");
        case ColBpm:        return e.bpm > 0.0f ? sureText (e.bpmFrom, e.bpmSure) : u8 ("desconocido");
        case ColNote:       return u8 ("Nota: ") + (e.noteFrom != Catalog::From::Unknown ? levelSureText (e.noteFrom, e.noteSure, e.noteLevel) : u8 ("desconocida"))
                                 + u8 ("\nTonalidad: ") + (e.keyRoot >= 0 ? levelSureText (e.keyFrom, e.keySure, e.keyLevel) : u8 ("desconocida"))
                                 + (e.tonalRoot >= 0 && e.keyRoot < 0 && e.noteClass < 0 ? u8 ("\nNota predominante: ") + Catalog::predominantText (e) + u8 (" (la que más suena; no es una tonalidad)") : juce::String())
                                 + (e.chordRoot >= 0 ? u8 ("\nAcorde: ") + Catalog::chordText (e) + u8 (" · ") + levelSureText (e.harmonyFrom, e.harmonySure, e.harmonyLevel) : juce::String())
                                 + (Catalog::tonalText (e).isNotEmpty() ? u8 ("\nEl análisis oye: ") + Catalog::tonalText (e) : juce::String())
                                 + (Catalog::notesText (e).isNotEmpty() ? u8 ("\nNotas que suenan: ") + Catalog::notesText (e) : juce::String())
                                 + (Catalog::chordQualityText (e).isNotEmpty() ? u8 ("\nAcorde: ") + Catalog::chordQualityText (e) : juce::String())
                                 + u8 ("\n(«?»: una estimación, no una tonalidad o nota segura)");
        default:            return e.path + (e.duplicateOf >= 0 ? u8 ("\nDuplicado: el mismo audio está en otro sitio") : juce::String())
                                 + (e.moved ? u8 ("\nMovido o renombrado: su análisis se ha conservado") : juce::String());
    }
}

void SampleBrowser::activate (int row)
{
    if (row < 0 || row >= (int) rows.size())
        return;
    if (rows[(size_t) row].folder)
    {
        if (searching())
            clearFilters();
        openFolder (rows[(size_t) row].file);
    }
    else
        loadRow (row);
}

void SampleBrowser::preview (int row)
{
    if (! listen || row < 0 || row >= (int) rows.size() || rows[(size_t) row].folder)
        return;
    proc.previewFile (rows[(size_t) row].file);
}

void SampleBrowser::loadRow (int row)
{
    const auto f = rows[(size_t) row].file;
    proc.stopPreview();
    proc.loadSample (f);
    loadedPath = f.getFullPathName();
    status.setText (u8 ("Cargado: ") + f.getFileName(), juce::dontSendNotification);
    fileList.repaint();
}

void SampleBrowser::cellClicked (int row, int, const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        fileList.selectRow (row);
        showTagMenu (row);
        return;
    }
    preview (row);
}
void SampleBrowser::cellDoubleClicked (int row, int, const juce::MouseEvent&) { activate (row); }
void SampleBrowser::returnKeyPressed (int row) { activate (row); }
void SampleBrowser::selectedRowsChanged (int row)     // the arrow keys hear each one
{
    if (refreshing)
        return;
    selectedPath = row >= 0 && row < (int) rows.size() && ! rows[(size_t) row].folder ? rows[(size_t) row].file.getFullPathName() : juce::String();
    preview (row);
    repaint (cardArea);
}

bool SampleBrowser::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        proc.stopPreview();
        if (onClose)
            onClose();
        return true;
    }
    const bool typing = search.hasKeyboardFocus (true) || bpmMin.hasKeyboardFocus (true) || bpmMax.hasKeyboardFocus (true);
    if (key == juce::KeyPress::backspaceKey && ! typing)
    {
        upButton.triggerClick();
        return true;
    }
    // 21-12-2026, the user: the right arrow plays the chosen file again from its start (once it has ended, or at any
    // time), also with Escuchar off
    if (key == juce::KeyPress::rightKey && ! typing)
    {
        const int row = fileList.getSelectedRow();
        if (row >= 0 && row < (int) rows.size() && ! rows[(size_t) row].folder)
        {
            proc.previewFile (rows[(size_t) row].file);
            return true;
        }
    }
    return false;
}

void SampleBrowser::timerCallback()
{
    if (! isVisible())
        return;
    if (searchCountdown > 0 && --searchCountdown == 0)
        refreshCountdown = 1;
    if (refreshCountdown > 0 && --refreshCountdown == 0)
    {
        if (recentMode && ! searching())
            startRecent();
        else
            refreshRows();
    }
}

// The catalogue moved on (a library read, files analysed): the states, and what the rows know, a few times a second.
void SampleBrowser::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (! isVisible())
        return;
    sourceList.repaint();
    updateFilterButtons();
    if (searching())
    {
        // half a second, or three times what the last one took: the results again (a search fills in as the analysis goes)
        if (refreshCountdown == 0 && ! searchRunning)
            refreshCountdown = std::max (15, (int) (searchMs * 0.09));
    }
    else
        fillKnown();
    repaint (cardArea);
}

//==============================================================================
// The card of the file selected: what it is, where each thing came from, how sure; the technical data; its state.
void SampleBrowser::paintCard (juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour (Theme::well);
    g.fillRoundedRectangle (area.toFloat(), 5.0f);
    auto r = area.reduced (8, 6);
    const auto row = fileList.getSelectedRow();
    if (row < 0 || row >= (int) rows.size() || rows[(size_t) row].folder)
    {
        g.setColour (Theme::dim);
        g.setFont (Theme::font (12.0f));
        g.drawFittedText (u8 ("Selecciona un archivo para ver lo que se sabe de él y de dónde sale cada dato."), r, juce::Justification::topLeft, 4);
        return;
    }
    const auto& sel = rows[(size_t) row];
    g.setColour (Theme::text);
    g.setFont (Theme::font (13.0f, true));
    g.drawText (sel.file.getFileName(), r.removeFromTop (18), juce::Justification::centredLeft, true);
    if (! sel.known)
    {
        g.setColour (Theme::dim);
        g.setFont (Theme::font (12.0f));
        g.drawFittedText (u8 ("Aún no está en el catálogo (se está leyendo su biblioteca)."), r, juce::Justification::topLeft, 3);
        return;
    }
    const auto& e = sel.entry;
    const auto line = [&] (const juce::String& label, const juce::String& value, const juce::String& from)
    {
        auto l = r.removeFromTop (16);
        if (l.getHeight() < 14)
            return;
        g.setFont (Theme::font (11.5f));
        g.setColour (Theme::dim);
        g.drawText (label, l.removeFromLeft (78), juce::Justification::centredLeft);
        g.setColour (value.isEmpty() ? Theme::dim : Theme::text);
        const auto shown = value.isEmpty() ? u8 ("desconocido") : value;
        const int w = juce::jmin (l.getWidth(), juce::GlyphArrangement::getStringWidthInt (Theme::font (11.5f), shown) + 6);
        g.drawText (shown, l.removeFromLeft (w), juce::Justification::centredLeft, true);
        if (from.isNotEmpty())
        {
            g.setColour (Theme::dim.withAlpha (0.8f));
            g.setFont (Theme::font (10.5f));
            g.drawText (from, l, juce::Justification::centredRight, true);
        }
    };
    line ("Familia", u8 (Catalog::instrumentName (e.instrument)), e.instrument >= 0 ? sureText (e.instFrom, e.instSure) : juce::String());
    line ("Etiquetas", Tags::text (e.tags), e.tagsEdited ? u8 ("tuyas") : e.tags.any() ? u8 ("nombre / carpeta") : juce::String());
    line ("Tipo", u8 (Catalog::kindName (e.kind)), e.kind >= 0 ? sureText (e.kindFrom, e.kindSure) : juce::String());
    line ("Contenido", Catalog::tonalText (e), e.tonalWhat != 0 ? u8 ("análisis") : juce::String());
    // 13-12-2026: the notes heard (never exact: an estimate unless the analysis is at its high level) and the chord's quality
    line ("Notas", Catalog::notesText (e), e.notesMask != 0 ? (e.tonalLevel >= 3 ? u8 ("análisis") : u8 ("análisis · estimación")) : juce::String());
    line ("Nota/acorde", e.chordRoot >= 0 && e.harmony == Catalog::Chord ? u8 ("Acorde ") + Catalog::chordQualityText (e) + " (" + Catalog::chordText (e) + ")" + (e.harmonyLevel == 2 ? "?" : "")
                                                                       : u8 (Catalog::harmonyName (e.harmony)),
          e.harmony >= 0 ? levelSureText (e.harmonyFrom, e.harmonySure, e.harmonyLevel) : juce::String());
    line ("Nota", noteCellText (e), e.noteFrom != Catalog::From::Unknown ? levelSureText (e.noteFrom, e.noteSure, e.noteLevel) : juce::String());
    line ("Tonalidad", e.keyRoot >= 0 ? u8 (KeyDetect::noteName (e.keyRoot)) + (e.keyMinor ? u8 (" menor") : u8 (" mayor")) + (e.keyLevel == 2 ? u8 ("?") : juce::String()) : juce::String(),
          e.keyRoot >= 0 ? levelSureText (e.keyFrom, e.keySure, e.keyLevel) : juce::String());
    line ("BPM", e.bpm > 0.0f ? juce::String (e.bpm, 1) : juce::String(), e.bpm > 0.0f ? sureText (e.bpmFrom, e.bpmSure) : juce::String());
    const char* registers[] = { "sub / muy grave", "grave", "medio", "agudo" };
    line ("Registro", e.registerBand >= 0 ? u8 (registers[e.registerBand]) : juce::String(), e.registerBand >= 0 ? u8 ("de la nota") : juce::String());
    line ("Sonido", e.tonal == 1 ? u8 ("tonal") : e.tonal == 0 ? u8 ("percusivo") : juce::String(), e.tonal >= 0 ? u8 ("análisis") : juce::String());
    line ("Suena", e.soundSeconds >= 0.0f ? lengthText (e.soundSeconds) + (e.seconds > 30.0 ? u8 (" (de los 30 s leídos)") : juce::String()) : juce::String(),
          e.soundSeconds >= 0.0f ? u8 ("análisis") : juce::String());
    r.removeFromTop (4);
    line (u8 ("Archivo"), e.format + u8 (" · ") + juce::String (e.rate / 1000.0, 1) + u8 (" kHz · ") + (e.channels == 1 ? u8 ("mono") : e.channels == 2 ? u8 ("estéreo") : juce::String (e.channels) + " canales")
                              + (e.bits > 0 ? u8 (" · ") + juce::String (e.bits) + " bits" : juce::String()), {});
    line (u8 ("Duración"), lengthText (e.seconds), {});
    juce::String state = e.stage < 2 ? u8 ("pendiente de analizar") : e.error.isNotEmpty() ? e.error : u8 ("analizado");
    if (e.duplicateOf >= 0)
        state << u8 (" · duplicado");
    if (e.moved)
        state << u8 (" · movido");
    line ("Estado", state, {});
    g.setFont (Theme::font (10.5f));
    g.setColour (Theme::dim);
    g.drawFittedText (e.path, r.removeFromTop (28), juce::Justification::topLeft, 2, 0.8f);
}

void SampleBrowser::paint (juce::Graphics& g)
{
    g.setColour (Theme::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    g.setColour (Theme::panelEdge);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f, 1.0f);
    g.setColour (Theme::text);
    g.setFont (Theme::caps (12.5f));
    g.drawText (u8 ("EXPLORADOR DE SAMPLES"), 14, 8, 260, 20, juce::Justification::centredLeft);
    g.setColour (Theme::dim);
    g.setFont (Theme::font (11.5f));
    const int total = catalogue->totalFiles();
    g.drawText (juce::String (total) + u8 (" archivos en el catálogo · clic: escuchar · doble clic o Intro: cargar · Esc: cerrar"),
                280, 8, getWidth() - 300, 20, juce::Justification::centredRight);
    if (sources.empty())
    {
        g.drawFittedText (u8 ("No encuentro la configuración de Ableton Live. Añade tus carpetas de samples (la de Splice, por ejemplo) con «+ Añadir carpeta»."),
                          sourceList.getBounds().reduced (8).withTrimmedTop (30), juce::Justification::topLeft, 6);
    }
    if (! cardArea.isEmpty())
        paintCard (g, cardArea);
}

void SampleBrowser::resized()
{
    auto r = getLocalBounds().reduced (12);
    r.removeFromTop (26);
    auto bottom = r.removeFromBottom (30);
    closeButton.setBounds (bottom.removeFromRight (80));
    bottom.removeFromRight (6);
    listenButton.setBounds (bottom.removeFromRight (90));
    bottom.removeFromRight (6);
    volumeSlider.setBounds (bottom.removeFromRight (220));
    volumeLabel.setBounds (bottom.removeFromRight (64));
    bottom.removeFromRight (10);
    latestButton.setBounds (bottom.removeFromRight (180));
    bottom.removeFromRight (6);
    errorsButton.setBounds (bottom.removeFromRight (110));
    bottom.removeFromRight (6);
    rescanButton.setBounds (bottom.removeFromRight (100));
    bottom.removeFromRight (8);
    status.setBounds (bottom);
    r.removeFromBottom (6);

    sourceList.setBounds (r.removeFromLeft (210));
    r.removeFromLeft (10);

    // the filters and the card
    auto right = r.removeFromRight (250);
    r.removeFromRight (10);
    filterTitle.setBounds (right.removeFromTop (18));
    const auto rowOf = [&right] (int h) { auto x = right.removeFromTop (h); right.removeFromTop (4); return x; };
    scopeBox.setBounds (rowOf (24));
    {
        auto a = rowOf (24);
        instrumentButton.setBounds (a.removeFromLeft (a.getWidth() / 2 - 2));
        a.removeFromLeft (4);
        tagButtons[Tags::Instrument].setBounds (a);
        auto b = rowOf (24);
        kindButton.setBounds (b.removeFromLeft (b.getWidth() / 2 - 2));
        b.removeFromLeft (4);
        tagButtons[Tags::Type].setBounds (b);
        auto c = rowOf (24);
        tagButtons[Tags::Genre].setBounds (c.removeFromLeft (c.getWidth() / 2 - 2));
        c.removeFromLeft (4);
        tagButtons[Tags::Character].setBounds (c);
    }
    harmonyBox.setBounds (rowOf (24));
    {
        auto k = rowOf (24);
        keyRootBox.setBounds (k.removeFromLeft (k.getWidth() / 2 - 2));
        k.removeFromLeft (4);
        keyModeBox.setBounds (k);
    }
    {
        auto b = rowOf (24);
        bpmLabel.setBounds (b.removeFromLeft (36));
        bpmMin.setBounds (b.removeFromLeft ((b.getWidth() - 6) / 2));
        b.removeFromLeft (6);
        bpmMax.setBounds (b);
    }
    halfDoubleToggle.setBounds (rowOf (20));
    soundBox.setBounds (rowOf (24));
    reliabilityBox.setBounds (rowOf (24));
    {
        auto t = rowOf (22);
        duplicatesToggle.setBounds (t.removeFromLeft (t.getWidth() - 96));
        clearButton.setBounds (t);
    }
    keyLabel.setBounds ({});
    right.removeFromTop (2);
    cardArea = right;

    auto top = r.removeFromTop (28);
    upButton.setBounds (top.removeFromLeft (32));
    top.removeFromLeft (6);
    search.setBounds (top.removeFromRight (std::min (280, top.getWidth() / 2)));
    pathLabel.setBounds (top);
    r.removeFromTop (4);
    tagBar.setBounds (r.removeFromTop (24));
    r.removeFromTop (4);
    fileList.setBounds (r);
    // the name takes what the other columns leave
    auto& header = fileList.getHeader();
    int others = 0;
    for (const int c : { (int) ColInstrument, (int) ColTags, (int) ColKind, (int) ColNote, (int) ColBpm, (int) ColLength, (int) ColPlace })
        others += header.getColumnWidth (c);
    header.setColumnWidth (ColName, std::max (140, r.getWidth() - others - 18));
}

//==============================================================================
// 13-12-2026: tags (Splice-like), their bar, their menus and the right click that corrects them.
void SampleBrowser::countTags()
{
    std::vector<int> counts ((size_t) Tags::count(), 0);
    for (const auto& r : rows)
        if (! r.folder && r.known)
            for (int t = 0; t < Tags::count(); ++t)
                if (r.entry.tags.test ((size_t) t))
                    ++counts[(size_t) t];
    tagCounts.clear();
    for (int t = 0; t < Tags::count(); ++t)
        if (counts[(size_t) t] > 0 || filter.tags.test ((size_t) t))
            tagCounts.push_back ({ t, counts[(size_t) t] });
    std::stable_sort (tagCounts.begin(), tagCounts.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
    tagBar.layout();
    tagBar.repaint();
}

void SampleBrowser::TagBar::layout()
{
    chips.clear();
    const auto font = Theme::font (11.5f);
    int x = 0;
    const auto place = [&] (int tag, int count, bool on)
    {
        const auto label = juce::String::fromUTF8 (Tags::name (tag)) + (on ? juce::String::fromUTF8 ("  \xc3\x97") : "  " + juce::String (count));
        const int w = juce::GlyphArrangement::getStringWidthInt (font, label) + 16;
        if (x + w > getWidth())
            return false;
        chips.push_back ({ tag, count, on, { x, 2, w, getHeight() - 4 } });
        x += w + 5;
        return true;
    };
    for (int t = 0; t < Tags::count(); ++t)
        if (owner.filter.tags.test ((size_t) t))
            place (t, 0, true);
    for (const auto& [t, n] : owner.tagCounts)
        if (! owner.filter.tags.test ((size_t) t) && n < owner.entryCount() + 1)
            if (! place (t, n, false))
                break;
}

void SampleBrowser::TagBar::paint (juce::Graphics& g)
{
    g.setFont (Theme::font (11.5f));
    if (chips.empty())
    {
        g.setColour (Theme::dim);
        g.drawText (juce::String::fromUTF8 ("Etiquetas: aparecen las de lo que se muestra (clic: filtrar por ella). Clic derecho en un archivo: corregir las suyas."),
                    getLocalBounds(), juce::Justification::centredLeft, true);
        return;
    }
    for (const auto& c : chips)
    {
        const auto b = c.bounds.toFloat();
        const auto colour = Tags::categoryOf (c.tag) == Tags::Genre ? Theme::accent2 : Tags::categoryOf (c.tag) == Tags::Character ? Theme::warning
                          : Tags::categoryOf (c.tag) == Tags::Type ? Theme::good : Theme::accent;
        g.setColour (c.on ? colour.withAlpha (0.85f) : Theme::well);
        g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
        g.setColour (colour.withAlpha (c.on ? 1.0f : 0.55f));
        g.drawRoundedRectangle (b.reduced (0.5f), b.getHeight() * 0.5f, 1.0f);
        g.setColour (c.on ? Theme::panel : Theme::text);
        const auto label = juce::String::fromUTF8 (Tags::name (c.tag)) + (c.on ? juce::String::fromUTF8 ("  \xc3\x97") : "  " + juce::String (c.count));
        g.drawText (label, c.bounds, juce::Justification::centred, false);
    }
}

void SampleBrowser::TagBar::mouseUp (const juce::MouseEvent& e)
{
    for (const auto& c : chips)
        if (c.bounds.contains (e.getPosition()))
        {
            owner.filter.tags.flip ((size_t) c.tag);
            owner.refreshRows();
            return;
        }
}

void SampleBrowser::showTagFilterMenu (Tags::Category category, juce::Component& button)
{
    juce::PopupMenu menu;
    auto& chosen = filter.anyOf[category];
    menu.addItem (1000, u8 ("Cualquiera"), true, chosen.none());
    menu.addSeparator();
    // how many of what is shown have each: the ones there are first
    for (int t = 0; t < Tags::count(); ++t)
        if (Tags::categoryOf (t) == category)
        {
            int n = 0;
            for (const auto& [tag, count] : tagCounts)
                if (tag == t)
                    n = count;
            menu.addItem (1 + t, juce::String::fromUTF8 (Tags::name (t)) + (n > 0 ? "  (" + juce::String (n) + ")" : juce::String()), true, chosen.test ((size_t) t));
        }
    juce::Component::SafePointer<SampleBrowser> self (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button), [self, category] (int r)
    {
        if (self == nullptr || r <= 0)
            return;
        auto& bits = self->filter.anyOf[category];
        if (r == 1000)
            bits.reset();
        else
            bits.flip ((size_t) (r - 1));
        self->refreshRows();
    });
}

void SampleBrowser::showTagMenu (int row)
{
    if (row < 0 || row >= (int) rows.size() || rows[(size_t) row].folder || ! rows[(size_t) row].known)
        return;
    const auto entry = rows[(size_t) row].entry;
    juce::PopupMenu menu;
    menu.addSectionHeader (u8 ("Etiquetas de ") + entry.name);
    for (int c = 0; c < Tags::NumCategories; ++c)
    {
        juce::PopupMenu sub;
        for (int t = 0; t < Tags::count(); ++t)
            if (Tags::categoryOf (t) == c)
                sub.addItem (1 + t, juce::String::fromUTF8 (Tags::name (t)), true, entry.tags.test ((size_t) t));
        menu.addSubMenu (u8 (Tags::categoryName ((Tags::Category) c)), sub);
    }
    menu.addSeparator();
    menu.addItem (1000, u8 ("Volver a las automáticas"), entry.tagsEdited);
    menu.addSectionHeader (u8 ("Se guardan solo en Reanima: el archivo no se toca."));
    juce::Component::SafePointer<SampleBrowser> self (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileList), [self, entry] (int r)
    {
        if (self == nullptr || r <= 0)
            return;
        auto& user = self->catalogue->userTags();
        if (r == 1000)
            user.reset (entry);
        else
            user.set (entry, r - 1, ! entry.tags.test ((size_t) (r - 1)), entry.autoTags);
        if (self->searching())
            self->refreshRows();
        else
        {
            self->fillKnown();
            self->countTags();
            self->fileList.repaint();
        }
        self->repaint (self->cardArea);
    });
}
