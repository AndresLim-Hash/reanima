#pragma once

#include "PluginProcessor.h"
#include "SampleLibrary.h"
#include "DiskThreads.h"

// A sample browser inside Reanima. Ableton cannot drop a sample from its Splice tab onto a third-party plug-in
// (Splice and Ableton document it: only onto tracks, Simpler and Sampler), so the Splice samples are reached
// from here: the folders are read from Live's own configuration (Library.cfg of the newest Live: where it puts
// what it downloads from Splice, its User Library and the user's Places, such as the Splice app's folder), never
// from a fixed path; folders of one's own can be added. A click hears a file (the preview, without touching the
// loaded sample); a double click (or Enter) loads it.
//
// 30-11-2026: every one of those folders is a library of the catalogue (Catalog::Catalogue): read with its
// subfolders and described (instrument, kind, note or chord, key, tempo, length...) in the background while the
// browser is open, without touching the files. Three columns: the libraries with their state; the files (the folder
// as it is, or what the filters find across a folder, a library or all of them), with columns that sort; the
// filters, and the card of the file selected, which says where each thing it knows came from.
class SampleBrowser : public juce::Component, private juce::TableListBoxModel, private juce::Timer, private juce::ChangeListener
{
public:
    explicit SampleBrowser (ReanimaProcessor& p);
    ~SampleBrowser() override;

    void resized() override;
    void paint (juce::Graphics& g) override;
    void visibilityChanged() override;
    bool keyPressed (const juce::KeyPress& key) override;
    std::function<void()> onClose;

    // Where the folders come from (public for the tests).
    struct Source { juce::String name; juce::File folder; bool favourite = false, recent = false; };
    static std::vector<Source> liveSources (const juce::File& libraryCfg);
    static std::vector<Source> liveFolders (const juce::File& libraryCfg);      // the same, without asking whether they are there
    static juce::File newestLiveLibraryCfg();
    // Every folder the browser knows (Live's, Splice's, the ones added): where a preset's missing sample is looked for.
    static std::vector<juce::File> libraryFolders();
    std::vector<Source> sources;
    void openSource (int index);
    void openFolder (const juce::File& folder);
    int entryCount() const noexcept { return (int) rows.size(); }

    // For the tests: the filters as they are set, and the rows shown.
    Catalog::Filter& filterForTests() noexcept { return filter; }
    void applyFiltersForTests() { refreshRows (true); }
    void searchForTests() { refreshRows(); }            // as the window does: the rows come later
    Catalog::Catalogue& catalogueForTests() noexcept { return *catalogue; }

private:
    struct Row
    {
        juce::File file;
        bool folder = false;
        bool known = false;         // in the catalogue
        Catalog::Entry entry;
    };
    enum Column { ColName = 1, ColInstrument, ColKind, ColNote, ColBpm, ColLength, ColPlace, ColTags };
    enum Scope { ScopeFolder, ScopeLibrary, ScopeAll };

    // the table
    int getNumRows() override { return (int) rows.size(); }
    void paintRowBackground (juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell (juce::Graphics&, int row, int column, int width, int height, bool selected) override;
    void cellClicked (int row, int column, const juce::MouseEvent&) override;
    void showTagMenu (int row);         // a right click on a file: its tags, to add or take away
    void cellDoubleClicked (int row, int column, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override;
    void selectedRowsChanged (int row) override;
    void sortOrderChanged (int column, bool forwards) override;
    juce::String getCellTooltip (int row, int column) override;

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void rebuildSources();
    void buildSources();            // with the folders that have answered
    void showSourceMenu (int index);
    void addFavourite();
    void startRecent();
    // now: the search is waited for (the tests); else its rows come when they are ready, and the old ones stay until then
    void refreshRows (bool now = false);             // the rows again: the folder (with what the catalogue knows) or the filters' results
    struct Order { int column = ColName; bool forwards = true, relevance = false; };
    static void sortRows (std::vector<Row>& r, Order order, const Catalog::Catalogue& c);
    Order orderNow() const { return { sortColumn, sortForwards, byRelevance && filter.text.isNotEmpty() }; }
    void showRows();                // the list again after `rows` changed: the selection follows its file, and nothing is heard
    void showSearch (std::vector<Row> found, int limit);
    void showFolder (const juce::Array<juce::File>& folders, const juce::Array<juce::File>& files);
    void listFolder();
    void fillKnown (bool now = false);
    // A question for a disk: `question` off this thread (it must not touch the window), then `answer` on it. Waited for up to
    // `ms` here, so that with a disk that answers all is as if it had been asked here.
    void askDisk (const juce::File& where, std::function<void()> question, std::function<void()> answer, int ms = 150);
    void activate (int row);
    void preview (int row);
    void loadRow (int row);
    void showFilterMenu (bool instruments);
    void showTagFilterMenu (Tags::Category category, juce::Component& button);
    void countTags();                   // what the tag bar offers: the tags of the rows shown, the most frequent first
    void updateFilterButtons();
    void clearFilters();
    int libraryOfSource (int index) const;
    static juce::String cellText (const Row& r, int column, const Catalog::Catalogue& c);
    juce::String cellText (const Row& r, int column) const { return cellText (r, column, *catalogue); }
    void paintCard (juce::Graphics& g, juce::Rectangle<int> area);
    bool searching() const;

    ReanimaProcessor& proc;
    juce::SharedResourcePointer<Catalog::Catalogue> catalogue;
    juce::SharedResourcePointer<DiskThreads> disks;
    std::map<juce::String, bool> thereNow;      // the folders asked for that have answered, and what
    juce::StringArray notAnswered;              // and those that have not
    juce::File folderListed;                    // the one the rows are of
    int folderRequest = 0, folderShown = 0, searchRequest = 0, knownRequest = 0;
    std::shared_ptr<std::atomic<int>> searchNow = std::make_shared<std::atomic<int>> (0);      // the last one asked for: the others give up
    bool searchRunning = false, knownRunning = false, knownAgain = false;
    double searchMs = 0.0;                      // what the last search took: they are repeated the less the longer they are
    bool refreshing = false;                    // the rows are being changed: a selection that moves with them is not the user's
    juce::ListBox sourceList { "fuentes" };
    juce::TableListBox fileList { "archivos" };
    struct SourceModel : juce::ListBoxModel
    {
        SampleBrowser& owner;
        explicit SourceModel (SampleBrowser& o) : owner (o) {}
        int getNumRows() override { return (int) owner.sources.size() + 1; }
        void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override;
        void listBoxItemClicked (int row, const juce::MouseEvent& e) override;
        juce::String getTooltipForRow (int row) override;
    } sourceModel { *this };

    juce::TextButton upButton { juce::String::fromUTF8 ("\xe2\x86\x91") }, closeButton { "Cerrar" }, listenButton;
    // 17-12-2026: the preview's volume, beside Escuchar (0: silence, 1: +6 dB; saved for every project)
    juce::Slider volumeSlider;
    juce::Label volumeLabel;
    static float volumeDb (double position) noexcept { return position <= 0.0 ? -100.0f : (float) (-48.0 + 54.0 * position); }
    // 29-11-2026: whatever Live hands over when a sample of its Splice tab is dragged onto a plug-in, what it downloads
    // lands in a folder of Splice that this browser reads: the newest of them loads with one click.
    juce::TextButton latestButton;
    void loadLatestSplice();
    std::vector<juce::File> spliceRoots() const;
    juce::TextEditor search;
    juce::Label pathLabel, status;

    // the filters (right column)
    juce::ComboBox scopeBox, harmonyBox, keyRootBox, keyModeBox, soundBox, reliabilityBox;
    juce::TextButton instrumentButton, kindButton, clearButton, rescanButton, errorsButton;
    juce::TextButton tagButtons[Tags::NumCategories];      // 13-12-2026: Instrumento, Tipo, Género, Carácter (tags)
    // The tag bar over the list (as Splice's): the tags asked for (lit, a click takes them away), then the most frequent
    // of what is shown, with how many have each (a click asks for it). Right click on a file: its own tags.
    struct TagBar : juce::Component, juce::SettableTooltipClient
    {
        SampleBrowser& owner;
        explicit TagBar (SampleBrowser& o) : owner (o) {}
        struct Chip { int tag; int count; bool on; juce::Rectangle<int> bounds; };
        std::vector<Chip> chips;
        void layout();
        void paint (juce::Graphics& g) override;
        void mouseUp (const juce::MouseEvent& e) override;
        void resized() override { layout(); }
    } tagBar { *this };
    std::vector<std::pair<int, int>> tagCounts;     // tag, rows that have it
    bool byRelevance = true;                        // a search's rows: the best first, until a column is clicked
    juce::ToggleButton halfDoubleToggle, duplicatesToggle;
    juce::TextEditor bpmMin, bpmMax;
    juce::Label filterTitle, bpmLabel, keyLabel;
    juce::Rectangle<int> cardArea;

    Catalog::Filter filter;
    int scope = ScopeFolder;
    juce::File folder, root;
    std::vector<Row> rows;
    int currentSource = -1;
    int sortColumn = ColName;
    bool sortForwards = true;
    bool listen = true, showingErrors = false, recentMode = false;
    int refreshCountdown = 0, searchCountdown = 0;
    juce::String selectedPath;

    // Searches and the list of recent files run on a thread of their own; their result comes back by message.
    JobPool pool { "Reanima buscador" };
    std::shared_ptr<std::atomic<bool>> cancel = std::make_shared<std::atomic<bool>> (false);
    std::shared_ptr<std::atomic<bool>> closing = std::make_shared<std::atomic<bool>> (false);      // set as it is deleted: every job stops
    bool rowsAreResults = false;            // the rows are what the filters found, not the folder or the recent files
    juce::String loadedPath;
    bool activeInCatalogue = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleBrowser)
};
