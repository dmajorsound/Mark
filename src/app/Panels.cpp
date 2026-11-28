#include "Panels.h"

namespace mark {

juce::Colour statusColour(Status s) {
    switch (s) { case Status::Pass: return pal().pass; case Status::Warn: return pal().warn; case Status::Fail: return pal().fail; default: return pal().info; }
}
juce::String statusText(Status s) {
    switch (s) { case Status::Pass: return "Pass"; case Status::Warn: return "Warn"; case Status::Fail: return "Fail"; default: return "Info"; }
}
juce::Colour verdictColour(Verdict v) {
    switch (v) { case Verdict::Approved: return pal().pass; case Verdict::ApprovedWithNotes: return pal().warn; default: return pal().fail; }
}

void drawPanelOutline(juce::Graphics& g, juce::Rectangle<int> r) {
    g.setColour(pal().ln);
    g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 10.0f, 1.0f);
}

void drawPanelTitle(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title, const juce::String& note) {
    const auto& p = pal();
    g.setColour(p.tb);
    g.fillRect(r);
    g.setColour(p.ln);
    g.fillRect(r.getX(), r.getBottom() - 1, r.getWidth(), 1);
    auto t = r.reduced(10, 0);
    g.setFont(uiFont(12.5f, true)); g.setColour(p.ink);
    const int tw = juce::GlyphArrangement::getStringWidthInt(uiFont(12.5f, true), title) + 4;
    g.drawText(title, t.removeFromLeft(tw), juce::Justification::centredLeft, false);
    g.setFont(uiFont(11.5f)); g.setColour(p.mu);
    g.drawText(note, t.withTrimmedLeft(8), juce::Justification::centredRight, true);
}

static void clipPanel(juce::Graphics& g, juce::Rectangle<int> r) {
    juce::Path clip; clip.addRoundedRectangle(r.toFloat(), 10.0f);
    g.reduceClipRegion(clip);
}

// ---------------------------------------------------------------------------------------------------------------------
WorkList::WorkList(Library& l) : lib(l) {
    list.setModel(this);
    list.setRowHeight(30);
    list.setOutlineThickness(0);
    addAndMakeVisible(list);
    getProperties().set("hint", "Files · every dropped file is analysed at once (batch). Click to review it"_u);
}

void WorkList::refresh() {
    updating = true;
    list.updateContent();
    if (lib.selected() >= 0) list.selectRow(lib.selected(), true, true);
    updating = false;
    list.setColour(juce::ListBox::backgroundColourId, pal().pn);
    list.repaint();
    repaint();
}

void WorkList::paint(juce::Graphics& g) {
    const auto& p = pal();
    drawPanel(g, getLocalBounds().toFloat(), p.pn);
    g.saveState(); clipPanel(g, getLocalBounds());
    int ready = 0; for (int i = 0; i < lib.size(); ++i) if (lib.at(i).state == Item::State::Ready) ++ready;
    drawPanelTitle(g, getLocalBounds().removeFromTop(34), "Files", lib.size() == 0 ? juce::String() : juce::String(ready) + " of " + juce::String(lib.size()) + " analysed");
    g.restoreState();
    if (lib.size() == 0) {
        g.setFont(uiFont(12.0f)); g.setColour(p.mu);
        g.drawFittedText("Drop audio files anywhere\nin the window.", getLocalBounds().withTrimmedTop(44).reduced(12, 0).removeFromTop(40), juce::Justification::centredTop, 2);
    }
}

void WorkList::resized() { list.setBounds(getLocalBounds().withTrimmedTop(34).reduced(1, 0).withTrimmedBottom(8)); }

int WorkList::getNumRows() { return lib.size(); }

void WorkList::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) {
    if (row < 0 || row >= lib.size()) return;
    const auto& p = pal();
    Item& it = lib.at(row);
    g.fillAll(selected ? p.sel : (row % 2 ? p.zeb : p.pn));
    auto r = juce::Rectangle<int>(0, 0, w, h).reduced(10, 0);
    auto pill = r.removeFromRight(58).toFloat().withSizeKeepingCentre(58.0f, 17.0f);
    if (it.state == Item::State::Ready) {
        static const char* shortText[] = { "OK", "Notes", "Fix" };
        drawChip(g, pill, shortText[(int)it.verdict], verdictColour(it.verdict));
    } else {
        g.setFont(uiFont(11.0f)); g.setColour(selected ? p.selInk : p.mu);
        g.drawText(it.state == Item::State::Failed ? "Error" : "...", pill, juce::Justification::centred, false);
    }
    r.removeFromRight(6);
    g.setFont(uiFont(12.5f, selected));
    g.setColour(selected ? p.selInk : p.ink);
    g.drawText(it.file.getFileNameWithoutExtension(), r, juce::Justification::centredLeft, true);
}

void WorkList::selectedRowsChanged(int row) {
    if (updating || row < 0) return;
    if (onSelect) onSelect(row);
}

// ---------------------------------------------------------------------------------------------------------------------
Findings::Findings(Library& l) : lib(l) {
    for (int i = 0; i < (int)lib.presets().size(); ++i) preset.addItem(lib.presets()[(size_t)i].name, i + 1);
    preset.setSelectedId(lib.presetIndex() + 1, juce::dontSendNotification);
    preset.onChange = [this] { if (onPreset) onPreset(preset.getSelectedId() - 1); };
    preset.getProperties().set("hint", "Exercise preset · the delivery rules every file is checked against"_u);
    addAndMakeVisible(preset);
    getProperties().set("hint", "Findings · machine checks against the preset. Click a finding to jump to its first marker"_u);
}

void Findings::refresh() { preset.setSelectedId(lib.presetIndex() + 1, juce::dontSendNotification); repaint(); }

void Findings::resized() { preset.setBounds(10, 34 + 8, getWidth() - 20, 28); }

int Findings::rowAt(juce::Point<int> pt) const {
    auto* it = const_cast<Library&>(lib).current();
    if (!it || pt.y < kTop) return -1;
    const int r = (pt.y - kTop) / kRow;
    return r < (int)it->checks.size() ? r : -1;
}

const Marker* Findings::firstMarker(const std::string& check) const {
    auto* it = const_cast<Library&>(lib).current();
    if (!it) return nullptr;
    for (const auto& m : it->markers) if (m.check == check && !m.ignored) return &m;
    return nullptr;
}

void Findings::paint(juce::Graphics& g) {
    const auto& p = pal();
    drawPanel(g, getLocalBounds().toFloat(), p.pn);
    g.saveState(); clipPanel(g, getLocalBounds());
    auto* it = lib.current();
    juce::String note;
    if (it && it->state == Item::State::Ready) {
        int f = 0, w = 0, i = 0;
        for (const auto& c : it->checks) { if (c.status == Status::Fail) ++f; else if (c.status == Status::Warn) ++w; else if (c.status == Status::Info) ++i; }
        note = juce::String(f) + " fail · "_u + juce::String(w) + " warn · "_u + juce::String(i) + " info";
    }
    drawPanelTitle(g, getLocalBounds().removeFromTop(34), "Findings", note);
    if (!it || it->state != Item::State::Ready) {
        g.setFont(uiFont(12.0f)); g.setColour(p.mu);
        g.drawText(it ? (it->state == Item::State::Failed ? it->error : juce::String("Analysing ...")) : juce::String("No file yet."),
                   getLocalBounds().withTrimmedTop(kTop).reduced(12, 6).removeFromTop(20), juce::Justification::centredLeft, true);
        g.restoreState();
        return;
    }
    for (int r = 0; r < (int)it->checks.size(); ++r) {
        const auto& c = it->checks[(size_t)r];
        auto row = juce::Rectangle<int>(0, kTop + r * kRow, getWidth(), kRow);
        if (row.getBottom() > getHeight() - 52) break;   // the verdict keeps its place at the bottom
        g.setColour(r == hover ? p.btnHi : (r % 2 ? p.zeb : p.pn));
        g.fillRect(row);
        auto in = row.reduced(10, 0);
        drawChip(g, in.removeFromLeft(44).toFloat().withSizeKeepingCentre(44.0f, 17.0f), statusText(c.status), statusColour(c.status));
        in.removeFromLeft(8);
        const Marker* m = firstMarker(c.id);
        if (m) {
            g.setFont(monoFont(11.5f, false)); g.setColour(p.ink);
            g.drawText(juce::String(formatTimecode(m->time, 25.0)), in.removeFromRight(84), juce::Justification::centredRight, false);
            in.removeFromRight(6);
        }
        g.setFont(uiFont(12.5f)); g.setColour(p.ink);
        g.drawText(c.label, in.withHeight(18).withY(row.getY() + 2), juce::Justification::bottomLeft, true);
        g.setFont(uiFont(11.0f)); g.setColour(p.mu);
        g.drawText(c.value, in.withHeight(15).withY(row.getY() + 19), juce::Justification::topLeft, true);
    }
    // QC verdict: a small friendly pill at the bottom
    auto bottom = getLocalBounds().removeFromBottom(46).reduced(10, 9);
    g.setColour(p.tb); g.fillRoundedRectangle(bottom.toFloat(), 8.0f);
    g.setColour(p.ln); g.drawRoundedRectangle(bottom.toFloat().reduced(0.5f), 8.0f, 1.0f);
    g.setFont(uiFont(12.0f, true)); g.setColour(p.ink);
    g.drawText("QC", bottom.reduced(10, 0), juce::Justification::centredLeft, false);
    const juce::String v = verdictText(it->verdict);
    const float pw = (float)juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f, true), v) + 26.0f;
    drawChip(g, bottom.toFloat().removeFromRight(pw + 8.0f).withSizeKeepingCentre(pw, 20.0f), v, verdictColour(it->verdict));
    g.restoreState();
}

void Findings::mouseMove(const juce::MouseEvent& e) {
    const int r = rowAt(e.getPosition());
    if (r != hover) { hover = r; repaint(); }
    auto* it = lib.current();
    if (it && r >= 0 && !it->checks[(size_t)r].hint.empty()) getProperties().set("hint", juce::String(it->checks[(size_t)r].label) + " · "_u + juce::String(it->checks[(size_t)r].hint));
    else getProperties().set("hint", "Findings · machine checks against the preset. Click a finding to jump to its first marker"_u);
}

void Findings::mouseUp(const juce::MouseEvent& e) {
    auto* it = lib.current();
    const int r = rowAt(e.getPosition());
    if (!it || r < 0) return;
    if (const Marker* m = firstMarker(it->checks[(size_t)r].id)) if (onJumpToMarker) onJumpToMarker(m->id);
}

// ---------------------------------------------------------------------------------------------------------------------
MarkerList::MarkerList(Library& l) : lib(l) {
    list.setModel(this);
    list.setRowHeight(26);
    list.setOutlineThickness(0);
    addAndMakeVisible(list);
    editor.setFont(uiFont(12.5f));
    editor.addListener(this);
    editor.setIndents(6, 4);
    addChildComponent(editor);
    getProperties().set("hint", "Markers · M sets one at the playhead, E edits the text, I ignores, Delete removes a hand-set marker"_u);
}

void MarkerList::refresh() {
    updating = true;
    list.updateContent();
    list.setColour(juce::ListBox::backgroundColourId, pal().pn);
    updating = false;
    list.repaint();
    repaint();
}

int MarkerList::selectedId() const {
    auto* it = const_cast<Library&>(lib).current();
    const int r = list.getSelectedRow();
    return it && r >= 0 && r < (int)it->markers.size() ? it->markers[(size_t)r].id : -1;
}

void MarkerList::select(int id) {
    auto* it = lib.current();
    if (!it) return;
    for (int r = 0; r < (int)it->markers.size(); ++r)
        if (it->markers[(size_t)r].id == id) { updating = true; list.selectRow(r); updating = false; return; }
    list.deselectAllRows();
}

void MarkerList::paint(juce::Graphics& g) {
    const auto& p = pal();
    drawPanel(g, getLocalBounds().toFloat(), p.pn);
    g.saveState(); clipPanel(g, getLocalBounds());
    auto* it = lib.current();
    int n = 0, ig = 0; if (it) for (const auto& m : it->markers) { ++n; if (m.ignored) ++ig; }
    drawPanelTitle(g, getLocalBounds().removeFromTop(34), "Markers", n == 0 ? juce::String("M sets one at the playhead") : juce::String(n) + (ig ? " · "_u + juce::String(ig) + " ignored" : juce::String()));
    g.restoreState();
}

void MarkerList::resized() { list.setBounds(getLocalBounds().withTrimmedTop(34).reduced(1, 0).withTrimmedBottom(6)); }

int MarkerList::getNumRows() { auto* it = lib.current(); return it ? (int)it->markers.size() : 0; }

void MarkerList::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) {
    auto* it = lib.current();
    if (!it || row < 0 || row >= (int)it->markers.size()) return;
    const auto& p = pal();
    const auto& m = it->markers[(size_t)row];
    g.fillAll(selected ? p.sel : (row % 2 ? p.zeb : p.pn));
    auto r = juce::Rectangle<int>(0, 0, w, h).reduced(10, 0);
    const juce::Colour ink = selected ? p.selInk : p.ink;
    const juce::Colour num = m.ignored ? p.mu : (m.status == Status::Fail ? p.failMark : p.coral);
    g.setFont(monoFont(12.0f, true)); g.setColour(selected ? p.selInk : num);
    g.drawText(juce::String(row + 1), r.removeFromLeft(24), juce::Justification::centredLeft, false);
    g.setFont(monoFont(11.5f, false)); g.setColour(selected ? p.selInk : p.mu);
    g.drawText(juce::String(formatTimecode(m.time, fps)), r.removeFromRight(84), juce::Justification::centredRight, false);
    r.removeFromRight(8);
    auto tag = r.removeFromRight(46);
    g.setFont(uiFont(10.5f)); g.setColour(selected ? p.selInk : p.mu);
    g.drawText(m.ignored ? "ignored" : (m.automatic ? "auto" : "by hand"), tag, juce::Justification::centredRight, false);
    g.setFont(uiFont(12.5f)); g.setColour(m.ignored ? (selected ? p.selInk.withAlpha(0.6f) : p.mu) : ink);
    g.drawText(m.text, r, juce::Justification::centredLeft, true);
    if (m.ignored) { g.setColour(p.mu.withAlpha(0.7f)); g.fillRect(r.getX(), h / 2, std::min(r.getWidth(), juce::GlyphArrangement::getStringWidthInt(uiFont(12.5f), m.text)), 1); }
}

void MarkerList::selectedRowsChanged(int row) {
    if (updating) return;
    if (editId >= 0) commit(true);
    auto* it = lib.current();
    if (it && row >= 0 && row < (int)it->markers.size() && onSelect) onSelect(it->markers[(size_t)row].id);
}

void MarkerList::listBoxItemDoubleClicked(int row, const juce::MouseEvent&) {
    auto* it = lib.current();
    if (it && row >= 0 && row < (int)it->markers.size()) edit(it->markers[(size_t)row].id);
}

void MarkerList::edit(int id) {
    auto* it = lib.current();
    if (!it) return;
    for (int r = 0; r < (int)it->markers.size(); ++r) {
        if (it->markers[(size_t)r].id != id) continue;
        select(id);
        list.scrollToEnsureRowIsOnscreen(r);
        auto rb = list.getRowPosition(r, true).translated(list.getX(), list.getY());
        editor.setBounds(rb.withTrimmedLeft(30).withTrimmedRight(146).reduced(0, 2));
        editor.setText(it->markers[(size_t)r].text, false);
        editor.selectAll();
        editId = id;
        editor.setVisible(true);
        editor.grabKeyboardFocus();
        return;
    }
}

void MarkerList::commit(bool keep) {
    const int id = editId;
    editId = -1;
    editor.setVisible(false);
    auto* it = lib.current();
    if (keep && it) {
        const juce::String t = editor.getText().trim();
        for (auto& m : it->markers) if (m.id == id && t.isNotEmpty()) m.text = t.toStdString();
        if (onChanged) onChanged();
    }
    refresh();
}

void MarkerList::textEditorReturnKeyPressed(juce::TextEditor&) { commit(true); }
void MarkerList::textEditorEscapeKeyPressed(juce::TextEditor&) { commit(false); }
void MarkerList::textEditorFocusLost(juce::TextEditor&) { if (editId >= 0) commit(true); }

} // namespace mark
