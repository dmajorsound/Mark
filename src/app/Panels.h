#pragma once
// The side panels of the Review page: the file list (worklist), the findings (QC) and the marker list.
#include "Library.h"
#include "Theme.h"

namespace mark {

juce::Colour statusColour(Status s);
juce::String statusText(Status s);
juce::Colour verdictColour(Verdict v);
// the QC verdict in words: teaching (Approved ...) or studio (Pass / Pass with notes / Fail)
juce::String verdictLabel(Verdict v, bool studio);

// the panel's rounded line, drawn last so title bars and rows never cover it
void drawPanelOutline(juce::Graphics& g, juce::Rectangle<int> r);

// panel title bar: 34 px, title left, a note right
// the fold / zoom buttons (MainComponent) sit at the right of a panel's title bar: the note keeps clear of them
constexpr int kTitleTools = 48;
void drawPanelTitle(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, const juce::String& note);

class WorkList : public juce::Component, private juce::ListBoxModel, private juce::Timer {
public:
    explicit WorkList(Library& l);
    void refresh();
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics& g) override { drawPanelOutline(g, getLocalBounds()); }
    void resized() override;
    std::function<void(int)> onSelect;                // library index
    std::function<void(int row)> onContextMenu;      // right-click on a file (library index; the selection includes it)
    std::vector<int> selectedRows() const;           // library indices; several with Cmd / Shift click
    void selectRows(const std::vector<int>& rows);   // library indices (the Finish page selects here too)
    void focusSearch() { search.grabKeyboardFocus(); }
private:
    // the files shown: all, or those whose name contains the search text (rows -> library indices)
    std::vector<int> shown;
    void rebuildShown();
    int rowOf(int libIndex) const;
    juce::TextEditor search;
    juce::TextButton sortBtn;
    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged(int row) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void timerCallback() override;   // moves the progress bars while files are analysed / searched
    Library& lib;
    juce::ListBox list;
    bool updating = false;
    float phase = 0.0f;
};

class Findings : public juce::Component {
public:
    explicit Findings(Library& l);
    void refresh();
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics& g) override { if (!embedded) drawPanelOutline(g, getLocalBounds()); }
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(); }
    bool jumpRow(int row);                     // to the finding's place in time (again: its next place)
    std::function<void(int)> onJumpToMarker;   // marker id
    // Bernd's own judgment of a finding instead of the machine's (set = false: back to the machine's)
    std::function<void(const std::string&, bool, Status)> onByHand;
    std::function<void(const std::string&, bool)> onIgnore;   // a finding away (true) or back (false)
    std::function<void(const std::string&)> onCommentForAll; // right-click a warning / fail: one sentence for every file with it
    double fps = 25.0;
    std::function<void(int)> onPreset;
    std::function<void(int)> onProgramme;   // Dolby E programme
    juce::ComboBox preset, programme;
    juce::TextButton models;                // M&E: download the speech models
private:
    bool showsProgramme() const;
    bool showsModels() const;
    // the rows: the findings that count, then (if any) "n ignored · show", then the ignored ones (when shown)
    // toggle: the row that shows / hides the ignored findings; passes: the row that opens the passed checks
    struct Row { const Check* check = nullptr; bool ignored = false, toggle = false, passes = false; };
    std::vector<Row> rows() const;
    juce::Rectangle<int> xButton(juce::Rectangle<int> row) const { return row.removeFromRight(34).withSizeKeepingCentre(24, 24); }
    juce::Rectangle<int> rowRect(int r) const;
    int rowAt(juce::Point<int>) const;
    const Marker* firstMarker(const std::string& check) const;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    int rowHeight() const;      // two lines (44) when all rows fit, else one line (34) and the list scrolls
    int listHeight() const { return getHeight() - 52 - kTop(); }
    int kTop() const { return (embedded ? 0 : 34) + 46 + (showsProgramme() ? 36 : 0) + (showsModels() ? 36 : 0); }
    Library& lib;
    int hover = -1, scroll = 0, lastRow = -1, nextPlace = 0;
    bool showIgnored = false, overX = false;
    bool showPasses = false;   // the passed checks are folded into one row (open: they show)
    bool folded(const Check& c) const;
public:
    bool embedded = false;   // inside the right column with tabs: no own panel and title
};

// marker groups for the filter: the automatic technical checks, the music cut hints, the speech hints, the own markers
enum MarkerKind { kTechnical = 1, kMusic = 2, kSpeech = 4, kOwn = 8, kAllMarkers = 15 };
inline int markerKind(const Marker& m) {
    if (!m.automatic) return kOwn;
    if (m.check == "music") return kMusic;
    if (m.check == "sense") return kSpeech;
    return kTechnical;
}

class MarkerList : public juce::Component, private juce::ListBoxModel, private juce::TextEditor::Listener, private juce::KeyListener {
public:
    explicit MarkerList(Library& l);
    void refresh();
    void select(int id);
    void edit(int id);            // the text of a marker, inline
    bool isEditing() const { return editId >= 0; }
    int selectedId() const;
    std::vector<int> selectedIds() const;   // every selected marker (Shift / Cmd click selects several)
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics& g) override { drawPanelOutline(g, getLocalBounds()); }
    void resized() override;
    std::function<void(int)> onSelect;     // marker id
    std::function<void()> onChanged;       // text edited
    std::function<void(int)> onDelete;     // Alt+click on a row: marker id
    std::function<void(int)> onFilter;     // the filter changed (MarkerKind bits) - the waveform shows the same
    juce::TextButton* titleButton = nullptr;   // shown at the right of the title row ("Listen to spots"), added by the owner
    int filter() const { return kind; }
    double fps = 25.0;
private:
    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged(int row) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void textEditorReturnKeyPressed(juce::TextEditor&) override;
    void textEditorEscapeKeyPressed(juce::TextEditor&) override;
    void textEditorFocusLost(juce::TextEditor&) override;
    // Tab / Shift+Tab while writing: keep the text, go on writing in the next / previous marker
    bool keyPressed(const juce::KeyPress&, juce::Component*) override;
    void commit(bool keep);
    Library& lib;
    juce::ListBox list;
    juce::TextEditor editor;
    int editId = -1;
    std::vector<int> editIds;              // several selected while editing: the text goes to all of them
    bool updating = false;
    // the filter: All / Technical / Music / Speech / Own (only the groups this file has)
    int kind = kAllMarkers;
    juce::OwnedArray<juce::TextButton> chips;
    std::vector<int> shown;                // list row -> index in the item's markers
    void rebuildShown();
    void layoutChips();
    int markerIndex(int row) const { return row >= 0 && row < (int)shown.size() ? shown[(size_t)row] : -1; }
};

} // namespace mark
