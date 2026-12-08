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
void drawPanelTitle(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, const juce::String& note);

class WorkList : public juce::Component, private juce::ListBoxModel, private juce::Timer {
public:
    explicit WorkList(Library& l);
    void refresh();
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics& g) override { drawPanelOutline(g, getLocalBounds()); }
    void resized() override;
    std::function<void(int)> onSelect;
    std::function<void(int row)> onContextMenu;      // right-click on a row (the selection already includes it)
    std::vector<int> selectedRows() const;           // several with Cmd / Shift click
    void selectRows(const std::vector<int>& rows);   // (the Finish page selects here too)
private:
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
    double fps = 25.0;
    std::function<void(int)> onPreset;
    std::function<void(int)> onProgramme;   // Dolby E programme
    juce::ComboBox preset, programme;
    juce::TextButton models;                // M&E: download the speech models
private:
    bool showsProgramme() const;
    bool showsModels() const;
    int rowAt(juce::Point<int>) const;
    const Marker* firstMarker(const std::string& check) const;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    int rowHeight() const;      // two lines (44) when all rows fit, else one line (34) and the list scrolls
    int listHeight() const { return getHeight() - 52 - kTop(); }
    int kTop() const { return (embedded ? 0 : 34) + 46 + (showsProgramme() ? 36 : 0) + (showsModels() ? 36 : 0); }
    Library& lib;
    int hover = -1, scroll = 0, lastRow = -1, nextPlace = 0;
public:
    bool embedded = false;   // inside the right column with tabs: no own panel and title
};

class MarkerList : public juce::Component, private juce::ListBoxModel, private juce::TextEditor::Listener, private juce::KeyListener {
public:
    explicit MarkerList(Library& l);
    void refresh();
    void select(int id);
    void edit(int id);            // the text of a marker, inline
    bool isEditing() const { return editId >= 0; }
    int selectedId() const;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics& g) override { drawPanelOutline(g, getLocalBounds()); }
    void resized() override;
    std::function<void(int)> onSelect;     // marker id
    std::function<void()> onChanged;       // text edited
    std::function<void(int)> onDelete;     // Alt+click on a row: marker id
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
    bool updating = false;
};

} // namespace mark
