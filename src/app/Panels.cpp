#include <algorithm>
#include "Panels.h"
#include "Lang.h"
#include "Settings.h"

namespace mark {

juce::Colour statusColour(Status s) {
    switch (s) { case Status::Pass: return pal().pass; case Status::Warn: return pal().warn; case Status::Fail: return pal().fail; default: return pal().info; }
}
juce::String statusText(Status s) {
    switch (s) { case Status::Pass: return T("Pass"); case Status::Warn: return T("Warn"); case Status::Fail: return T("Fail"); default: return T("Info"); }
}
juce::Colour verdictColour(Verdict v) {
    switch (v) { case Verdict::Approved: return pal().pass; case Verdict::ApprovedWithNotes: return pal().warn; default: return pal().fail; }
}

juce::String verdictLabel(Verdict v, bool studio) {
    if (!studio) return juce::String::fromUTF8(verdictText(v));   // the core's texts are UTF-8 (German umlauts)
    switch (v) { case Verdict::Approved: return T("Pass"); case Verdict::ApprovedWithNotes: return T("Pass with notes"); case Verdict::NeedsCorrection: break; }
    return T("Fail");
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
    list.setRowHeight(34);
    list.setOutlineThickness(0);
    list.setMultipleSelectionEnabled(true);
    addAndMakeVisible(list);
    // search and order above the list
    search.setTextToShowWhenEmpty(T("Search name ..."), pal().mu);
    search.setFont(uiFont(12.5f));
    search.setIndents(8, 6);
    search.getProperties().set("hint", "Search · shows only the files whose name contains the text (Esc clears it)"_u);
    search.onTextChange = [this] { rebuildShown(); refresh(); };
    search.onEscapeKey = [this] { search.clear(); rebuildShown(); refresh(); unfocusAllComponents(); };
    search.onReturnKey = [this] { if (!shown.empty() && onSelect) onSelect(shown[0]); };
    addAndMakeVisible(search);
    sortBtn.getProperties().set("hint", "Order of the list: as added, last name A-Z or Z-A");
    sortBtn.onClick = [this] {
        juce::PopupMenu m;
        m.addItem(1, T("As added"), true, lib.sortMode() == 0);
        m.addItem(2, T("Last name A-Z"), true, lib.sortMode() == 1);
        m.addItem(3, T("Last name Z-A"), true, lib.sortMode() == 2);
        juce::Component::SafePointer<WorkList> self(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&sortBtn), [self](int r) { if (self && r > 0) self->lib.setSortMode(r - 1); });
    };
    addAndMakeVisible(sortBtn);
    startTimerHz(30);
    getProperties().set("hint", "Files · click to review, Cmd / Shift click selects several, right-click exports, renames or removes · Delete takes the selected files off the list"_u);
}

void WorkList::rebuildShown() {
    shown.clear();
    const juce::String q = search.getText().trim();
    for (int i = 0; i < lib.size(); ++i)
        if (q.isEmpty() || lib.at(i).displayName().containsIgnoreCase(q) || lib.at(i).file.getFileName().containsIgnoreCase(q)) shown.push_back(i);
}
int WorkList::rowOf(int libIndex) const {
    for (int r = 0; r < (int)shown.size(); ++r) if (shown[(size_t)r] == libIndex) return r;
    return -1;
}

void WorkList::refresh() {
    updating = true;
    // the selection by file (rows move when the list is sorted or filtered)
    std::vector<int> sel = selectedRows();
    rebuildShown();
    list.updateContent();
    juce::SparseSet<int> set;
    for (int li : sel) if (const int r = rowOf(li); r >= 0) set.addRange({ r, r + 1 });
    list.setSelectedRows(set, juce::dontSendNotification);
    // keep a multi-selection as long as it contains the file under review
    if (const int r = rowOf(lib.selected()); r >= 0 && !list.isRowSelected(r)) list.selectRow(r, true, true);
    const juce::String sortText[] = { T("As added"), T("A-Z"), T("Z-A") };
    sortBtn.setButtonText(sortText[lib.sortMode()]);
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
    drawPanelTitle(g, getLocalBounds().removeFromTop(34), T(lib.studioMode ? "Masters" : "Files"), lib.size() == 0 ? juce::String() : TF("{1} of {2} analysed", ready, lib.size()));
    // still working: a bar under the title (how many are done, and a moving part so it is clear MARK works)
    if (ready < lib.size()) {
        auto bar = juce::Rectangle<float>(10.0f, 31.0f, (float)getWidth() - 20.0f, 3.0f);
        g.setColour(p.ln); g.fillRoundedRectangle(bar, 1.5f);
        g.setColour(p.accent); g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * (float)ready / (float)lib.size()), 1.5f);
        const float w = bar.getWidth() * 0.18f, x = bar.getX() + (bar.getWidth() + w) * phase - w;
        g.setColour(p.accent.withAlpha(0.55f));
        g.fillRoundedRectangle(juce::Rectangle<float>(x, bar.getY(), w, bar.getHeight()).getIntersection(bar), 1.5f);
    }
    g.restoreState();
    if (lib.size() == 0) {
        g.setFont(uiFont(12.0f)); g.setColour(p.mu);
        g.drawFittedText(T("Drop audio files anywhere\nin the window."), getLocalBounds().withTrimmedTop(44).reduced(12, 0).removeFromTop(40), juce::Justification::centredTop, 2);
    }
}

void WorkList::timerCallback() {
    bool busy = false;
    for (int i = 0; i < lib.size(); ++i) busy = busy || lib.at(i).state == Item::State::Analysing || lib.at(i).state == Item::State::Queued || lib.at(i).meRunning;
    if (!busy) return;
    phase = std::fmod(phase + 0.025f, 1.0f);
    repaint(0, 28, getWidth(), 8);
    list.repaint();
}

void WorkList::resized() {
    auto r = getLocalBounds().withTrimmedTop(34).reduced(1, 0).withTrimmedBottom(8);
    auto top = r.removeFromTop(36).reduced(9, 4);
    const int sw = std::max(juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), T("As added")), juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), "Z-A")) + 26;   // i18n: no
    sortBtn.setBounds(top.removeFromRight(sw));
    top.removeFromRight(6);
    search.setBounds(top);
    list.setBounds(r);
}

int WorkList::getNumRows() { return (int)shown.size(); }

void WorkList::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) {
    if (row < 0 || row >= (int)shown.size() || shown[(size_t)row] >= lib.size()) return;
    const auto& p = pal();
    Item& it = lib.at(shown[(size_t)row]);
    g.fillAll(selected ? p.sel : (row % 2 ? p.zeb : p.pn));
    auto r = juce::Rectangle<int>(0, 0, w, h).reduced(10, 0);
    auto pill = r.removeFromRight(62).toFloat().withSizeKeepingCentre(62.0f, 20.0f);
    if (it.state == Item::State::Ready) {
        static const char* shortText[] = { N("OK"), N("Notes "), N("Fix") };   // "Notes " (with a space): the short German word for the pill
        static const char* shortStudio[] = { N("OK"), N("Check"), N("Fail") };
        drawChip(g, pill, T((lib.studioMode ? shortStudio : shortText)[(int)it.qc()]), verdictColour(it.qc()));
    } else if (it.state == Item::State::Failed) {
        g.setFont(uiFont(11.0f)); g.setColour(selected ? p.selInk : p.mu);
        g.drawText(T("Error"), pill, juce::Justification::centred, false);
    } else {   // being analysed (or waiting): a moving bar instead of the result
        auto bar = pill.withSizeKeepingCentre(pill.getWidth() - 6.0f, 6.0f);
        g.setColour(p.ln); g.fillRoundedRectangle(bar, 3.0f);
        const float w = bar.getWidth() * 0.4f, x = bar.getX() + (bar.getWidth() + w) * phase - w;
        g.setColour(it.state == Item::State::Analysing ? p.accent : p.mu);
        g.fillRoundedRectangle(juce::Rectangle<float>(x, bar.getY(), w, bar.getHeight()).getIntersection(bar), 3.0f);
    }
    // M&E voice search running: its progress as a thin line along the bottom of the row
    if (it.meRunning) {
        g.setColour(p.ln); g.fillRect(10, h - 3, w - 20, 2);
        g.setColour(p.accent); g.fillRect(10, h - 3, (int)((w - 20) * it.meProgress), 2);
    }
    r.removeFromRight(6);
    // the grade or points once Bernd has reviewed it
    if (it.state == Item::State::Ready && it.reviewed && !lib.studioMode) {
        const auto& gr = lib.presets()[(size_t)lib.presetIndex()].grading;
        const juce::String res = gr.mode == Grading::Mode::Grade ? juce::String(it.result.grade) : juce::String(formatNumber(it.result.exercisePoints));
        g.setFont(monoFont(12.0f, true)); g.setColour(selected ? p.selInk : p.ink);
        g.drawText(res, r.removeFromRight(36), juce::Justification::centredRight, false);
        r.removeFromRight(6);
    }
    g.setFont(uiFont(12.5f, selected));
    g.setColour(selected ? p.selInk : p.ink);
    g.drawText(it.displayName(), r, juce::Justification::centredLeft, true);
}

void WorkList::selectedRowsChanged(int row) {
    if (updating || row < 0 || row >= (int)shown.size()) return;
    if (onSelect) onSelect(shown[(size_t)row]);
}

void WorkList::listBoxItemClicked(int row, const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu() || row < 0 || row >= (int)shown.size()) return;
    if (!list.isRowSelected(row)) list.selectRow(row);
    if (onContextMenu) onContextMenu(shown[(size_t)row]);
}

std::vector<int> WorkList::selectedRows() const {
    std::vector<int> v;
    const auto sel = list.getSelectedRows();
    for (int i = 0; i < sel.size(); ++i) if (sel[i] >= 0 && sel[i] < (int)shown.size()) v.push_back(shown[(size_t)sel[i]]);
    return v;
}

void WorkList::selectRows(const std::vector<int>& libIndices) {
    juce::SparseSet<int> set;
    for (int li : libIndices) if (const int r = rowOf(li); r >= 0) set.addRange({ r, r + 1 });
    updating = true;
    list.setSelectedRows(set, juce::dontSendNotification);
    updating = false;
    list.repaint();
}

// ---------------------------------------------------------------------------------------------------------------------
Findings::Findings(Library& l) : lib(l) {
    fillPresetCombo(preset, lib.presets(), true);
    preset.setSelectedId(lib.presetIndex() + 1, juce::dontSendNotification);
    preset.onChange = [this] { if (onPreset) onPreset(preset.getSelectedId() - 1); };
    preset.getProperties().set("hint", "Exercise preset · the delivery rules every file is checked against"_u);
    addAndMakeVisible(preset);
    programme.onChange = [this] { if (onProgramme && programme.getSelectedId() > 0) onProgramme(programme.getSelectedId() - 1); };
    programme.getProperties().set("hint", "Dolby E · the programme MARK decodes, plays and checks"_u);
    addChildComponent(programme);
    models.getProperties().set("hint", "M&E and speech check: Silero VAD, Demucs, Whisper small (MIT) and Qwen3 4B (Apache 2.0), downloaded once into the data folder"_u);
    models.onClick = [this] { lib.downloadSpeechModels(); };
    addChildComponent(models);
    getProperties().set("hint", "Findings · machine checks against the preset. Click a finding to jump to its timecode, click again for the next one"_u);
}

bool Findings::showsModels() const {
    const int pi = lib.presetIndex();
    if (pi < 0 || pi >= (int)lib.presets().size()) return false;
    const Preset& p = lib.presets()[(size_t)pi];
    if (!p.meCheck && !p.senseCheck) return false;
    if (lib.downloadingModels()) return true;
    // only while the selected file still waits for its voice search or speech check
    auto* it = const_cast<Library&>(lib).current();
    return it && ((p.meCheck && !it->report.me.done) || (p.senseCheck && !it->report.sense.done)) && !lib.missingModels().empty();
}

bool Findings::showsProgramme() const {
    auto* it = const_cast<Library&>(lib).current();
    return it && it->report.dolbyE.decoded && it->report.dolbyE.programmes.size() > 1;
}

void Findings::refresh() {
    if (!preset.isPopupActive()) fillPresetCombo(preset, lib.presets(), true);   // names, folders and order may have changed
    preset.setSelectedId(lib.presetIndex() + 1, juce::dontSendNotification);
    const bool show = showsProgramme();
    if (show) {
        const auto& d = lib.current()->report.dolbyE;
        programme.clear(juce::dontSendNotification);
        for (size_t i = 0; i < d.programmes.size(); ++i)
            programme.addItem("Dolby E " + juce::String(d.config) + " · "_u + TF("programme {1}: {2}", (int)i + 1, juce::String(d.programmes[i])), (int)i + 1);   // i18n: no
        programme.setSelectedId(d.programme + 1, juce::dontSendNotification);
    }
    const bool showM = showsModels();
    if (showM) {
        models.setButtonText(lib.downloadingModels() ? lib.modelDownloadText
                             : lib.modelDownloadFailed ? lib.modelDownloadText + T(" · try again")
                             : TF("Download the speech models ({1} MB)", (int)std::lround(lib.missingMegabytes())));
        models.setEnabled(!lib.downloadingModels());
    }
    if (show != programme.isVisible() || showM != models.isVisible()) { programme.setVisible(show); models.setVisible(showM); resized(); }
    repaint();
}

void Findings::resized() {
    preset.setBounds(10, (embedded ? 0 : 34) + 8, getWidth() - 20, 28);
    programme.setBounds(10, preset.getBottom() + 8, getWidth() - 20, 28);
    models.setBounds(10, (programme.isVisible() ? programme.getBottom() : preset.getBottom()) + 8, getWidth() - 20, 28);
}

std::vector<Findings::Row> Findings::rows() const {
    std::vector<Row> out;
    auto* it = const_cast<Library&>(lib).current();
    if (!it) return out;
    for (const auto& c : it->checks) out.push_back({ &c, false, false });
    if (!it->ignoredList.empty()) {
        out.push_back({ nullptr, false, true });
        if (showIgnored) for (const auto& c : it->ignoredList) out.push_back({ &c, true, false });
    }
    return out;
}

int Findings::rowHeight() const {
    const int n = (int)rows().size();
    return n * 44 <= listHeight() ? 44 : 34;
}

juce::Rectangle<int> Findings::rowRect(int r) const { return { 0, kTop() + r * rowHeight() - scroll, getWidth(), rowHeight() }; }

int Findings::rowAt(juce::Point<int> pt) const {
    if (pt.y < kTop() || pt.y >= kTop() + listHeight()) return -1;
    const int r = (pt.y - kTop() + scroll) / rowHeight();
    return r < (int)rows().size() ? r : -1;
}

void Findings::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) {
    const int n = (int)rows().size();
    const int maxScroll = std::max(0, n * rowHeight() - listHeight());
    scroll = juce::jlimit(0, maxScroll, scroll - (int)std::lround(w.deltaY * 120.0f));
    repaint();
}

const Marker* Findings::firstMarker(const std::string& check) const {
    auto* it = const_cast<Library&>(lib).current();
    if (!it) return nullptr;
    for (const auto& m : it->markers) if (m.check == check && !m.ignored) return &m;
    return nullptr;
}

void Findings::paint(juce::Graphics& g) {
    const auto& p = pal();
    if (embedded) g.fillAll(p.pn); else drawPanel(g, getLocalBounds().toFloat(), p.pn);
    g.saveState(); if (!embedded) clipPanel(g, getLocalBounds());
    auto* it = lib.current();
    juce::String note;
    if (it && it->state == Item::State::Ready) {
        int f = 0, w = 0, i = 0;
        for (const auto& c : it->checks) { if (c.status == Status::Fail) ++f; else if (c.status == Status::Warn) ++w; else if (c.status == Status::Info) ++i; }
        note = TF("{1} fail · {2} warn · {3} info", f, w, i);
    }
    if (!embedded) drawPanelTitle(g, getLocalBounds().removeFromTop(34), T("Findings"), note);
    if (!it || it->state != Item::State::Ready) {
        g.setFont(uiFont(12.0f)); g.setColour(p.mu);
        g.drawText(it ? (it->state == Item::State::Failed ? T(it->error) : T("Analysing ...")) : T("No file yet."),
                   getLocalBounds().withTrimmedTop(kTop()).reduced(12, 6).removeFromTop(20), juce::Justification::centredLeft, true);
        g.restoreState();
        return;
    }
    const auto rs = rows();
    const int rh = rowHeight(), n = (int)rs.size();
    scroll = juce::jlimit(0, std::max(0, n * rh - listHeight()), scroll);
    {
        juce::Graphics::ScopedSaveState clipRows(g);
        g.reduceClipRegion(0, kTop(), getWidth(), listHeight());
        int stripe = 0;
        for (int r = 0; r < n; ++r) {
            auto row = rowRect(r);
            if (row.getBottom() < kTop() || row.getY() > kTop() + listHeight()) { ++stripe; continue; }
            if (rs[(size_t)r].toggle) {   // the row that shows / hides the ignored findings
                g.setColour(r == hover ? p.btnHi : p.pn); g.fillRect(row);
                g.setColour(p.ln); g.fillRect(row.getX() + 10, row.getY(), row.getWidth() - 20, 1);
                g.setFont(uiFont(12.0f)); g.setColour(r == hover ? p.ink : p.mu);
                g.drawText((showIgnored ? TF("{1} ignored · hide", (int)it->ignoredList.size()) : TF("{1} ignored · show", (int)it->ignoredList.size())), row.reduced(12, 0), juce::Justification::centredLeft, false);
                continue;
            }
            const auto& c = *rs[(size_t)r].check;
            const bool ign = rs[(size_t)r].ignored;
            g.setColour(r == hover ? p.btnHi : (stripe++ % 2 ? p.zeb : p.pn));
            g.fillRect(row);
            auto in = row.reduced(10, 0);
            // as wide as the widest of the four words in MARK's language (German "Warnung" is longer than "Warn")
            static int chipW = 0; static Lang chipLang = Lang::En;
            if (chipW == 0 || chipLang != language()) {
                chipLang = language(); chipW = 50;
                for (Status st : { Status::Pass, Status::Warn, Status::Fail, Status::Info })
                    chipW = std::max(chipW, juce::GlyphArrangement::getStringWidthInt(uiFont(10.5f, true), statusText(st)) + 18);
            }
            drawChip(g, in.removeFromLeft(chipW).toFloat().withSizeKeepingCentre((float)chipW, 20.0f), statusText(c.status), ign ? p.mu : statusColour(c.status));
            in.removeFromLeft(8);
            // on hover: x (ignore) for warnings and fails, the round arrow (back) for ignored ones
            const bool canX = ign || c.status == Status::Warn || c.status == Status::Fail;
            if (r == hover && canX) {
                const auto xb = xButton(row);
                g.setColour(overX ? p.ink.withAlpha(0.12f) : p.ink.withAlpha(0.0f)); g.fillRoundedRectangle(xb.toFloat(), 5.0f);
                g.setColour(overX ? p.ink : p.mu);
                const auto xc = xb.toFloat().reduced(7.0f);
                if (!ign) {
                    g.drawLine(xc.getX(), xc.getY(), xc.getRight(), xc.getBottom(), 1.6f);
                    g.drawLine(xc.getRight(), xc.getY(), xc.getX(), xc.getBottom(), 1.6f);
                } else {
                    juce::Path a; a.addCentredArc(xc.getCentreX(), xc.getCentreY(), 5.0f, 5.0f, 0.0f, -2.4f, 2.0f, true);
                    g.strokePath(a, juce::PathStrokeType(1.5f));
                    juce::Path head; const float hx = xc.getCentreX() + 5.0f * std::sin(-2.4f), hy = xc.getCentreY() - 5.0f * std::cos(-2.4f);
                    head.addTriangle(hx - 3.0f, hy - 1.0f, hx + 2.0f, hy - 3.5f, hx + 1.0f, hy + 2.5f);
                    g.fillPath(head);
                }
                in.setRight(xb.getX() - 4);
            }
            const Marker* m = ign ? nullptr : firstMarker(c.id);
            if (m && in.getWidth() > 160) {
                g.setFont(monoFont(11.5f, false)); g.setColour(p.ink);
                g.drawText(juce::String(formatTimecode(it->tcStart + m->time, fps)), in.removeFromRight(100), juce::Justification::centredRight, false);
                in.removeFromRight(6);
            }
            const juce::Colour ink = ign ? p.mu : p.ink;
            if (rh >= 44) {
                g.setFont(uiFont(12.5f)); g.setColour(ink);
                g.drawText(c.label, in.withHeight(20).withY(row.getY() + 3), juce::Justification::bottomLeft, true);
                g.setFont(uiFont(11.0f)); g.setColour(p.mu);
                g.drawText(ign ? T("ignored: does not count") : juce::String(c.value), in.withHeight(17).withY(row.getY() + 23), juce::Justification::topLeft, true);
            } else {
                // one line: the label left, the value after it (cut if it does not fit)
                g.setFont(uiFont(12.5f)); g.setColour(ink);
                const juce::String label(c.label);
                const int lw = std::min(in.getWidth(), juce::GlyphArrangement::getStringWidthInt(uiFont(12.5f), label) + 2);
                g.drawText(label, in.removeFromLeft(lw), juce::Justification::centredLeft, true);
                in.removeFromLeft(10);
                if (in.getWidth() >= 44) {   // the value only where it has room (the full text is in the hint)
                    g.setFont(uiFont(11.0f)); g.setColour(p.mu);
                    g.drawText(ign ? T("ignored: does not count") : juce::String(c.value), in, juce::Justification::centredLeft, true);
                }
            }
        }
    }
    // QC verdict: a small friendly pill at the bottom
    auto bottom = getLocalBounds().removeFromBottom(46).reduced(10, 9);
    g.setColour(p.tb); g.fillRoundedRectangle(bottom.toFloat(), 8.0f);
    g.setColour(p.ln); g.drawRoundedRectangle(bottom.toFloat().reduced(0.5f), 8.0f, 1.0f);
    g.setFont(uiFont(12.0f, true)); g.setColour(p.ink);
    g.drawText("QC", bottom.reduced(10, 0), juce::Justification::centredLeft, false);
    const juce::String v = verdictLabel(it->qc(), lib.studioMode);
    const float pw = (float)juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f, true), v) + 26.0f;
    drawChip(g, bottom.toFloat().removeFromRight(pw + 8.0f).withSizeKeepingCentre(pw, 20.0f), v, verdictColour(it->qc()));
    g.restoreState();
}

void Findings::mouseMove(const juce::MouseEvent& e) {
    const int r = rowAt(e.getPosition());
    const auto rs = rows();
    const Row* row = r >= 0 ? &rs[(size_t)r] : nullptr;
    const bool canX = row && row->check && (row->ignored || row->check->status == Status::Warn || row->check->status == Status::Fail);
    const bool ox = canX && xButton(rowRect(r)).contains(e.getPosition());
    if (r != hover || ox != overX) { hover = r; overX = ox; repaint(); }
    auto* it = lib.current();
    // a pointing hand where a click does something: the x, the toggle row, findings with a place in time
    const bool clickable = ox || (row && row->toggle) || (row && row->check && !row->ignored && firstMarker(row->check->id));
    setMouseCursor(clickable ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    if (ox) getProperties().set("hint", row->ignored ? T("Count this finding again (and show its markers)") : T("Ignore this finding: out of the list, the QC suggestion, the points and the sheets"));
    else if (row && row->toggle) getProperties().set("hint", T("Show or hide the ignored findings (to take one back)"));
    else if (it && row && row->check) {
        const auto& c = *row->check;
        getProperties().set("hint", juce::String(c.label) + ": " + juce::String(c.value) + (c.hint.empty() ? juce::String() : " · "_u + juce::String(c.hint)));
    }
    else getProperties().set("hint", "Findings · machine checks against the preset. Click a finding to jump to its timecode, click again for the next one. x on the right: ignore it"_u);
}

void Findings::mouseDown(const juce::MouseEvent& e) {
    const int r = rowAt(e.getPosition());
    const auto rs = rows();
    if (r < 0) return;
    const Row row = rs[(size_t)r];
    if (row.toggle) { showIgnored = !showIgnored; repaint(); return; }
    const bool canX = row.check && (row.ignored || row.check->status == Status::Warn || row.check->status == Status::Fail);
    if (canX && xButton(rowRect(r)).contains(e.getPosition())) {
        const std::string id = row.check->id;   // copied: the list changes under it
        hover = -1; overX = false; lastRow = -1;
        if (onIgnore) onIgnore(id, !row.ignored);
        return;
    }
    if (!row.ignored) jumpRow(r);   // at once, on the press
}

// a finding with a place in time: the playhead goes there; clicking the same finding again goes to its next place
bool Findings::jumpRow(int r) {
    const auto rs = rows();
    auto* it = lib.current();
    if (!it || r < 0 || r >= (int)rs.size() || !rs[(size_t)r].check || rs[(size_t)r].ignored) return false;
    std::vector<const Marker*> at;
    for (const auto& m : it->markers) if (m.check == rs[(size_t)r].check->id && !m.ignored) at.push_back(&m);
    if (at.empty()) { lastRow = -1; return false; }
    std::sort(at.begin(), at.end(), [](const Marker* a, const Marker* b) { return a->time < b->time; });
    nextPlace = r == lastRow ? (nextPlace + 1) % (int)at.size() : 0;
    lastRow = r;
    if (onJumpToMarker) onJumpToMarker(at[(size_t)nextPlace]->id);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
MarkerList::MarkerList(Library& l) : lib(l) {
    list.setModel(this);
    list.setRowHeight(30);
    list.setOutlineThickness(0);
    addAndMakeVisible(list);
    editor.setFont(uiFont(12.5f));
    editor.addListener(this);
    editor.addKeyListener(this);
    editor.setTabKeyUsedAsCharacter(false);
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
    drawPanelTitle(g, getLocalBounds().removeFromTop(34), T("Markers"), n == 0 ? T("M sets one at the playhead") : juce::String(n) + (ig ? " · "_u + TF("{1} ignored", ig) : juce::String()));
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
    const juce::Colour num = m.ignored ? p.mu : (m.status == Status::Fail ? p.failMark : m.status == Status::Info && m.automatic ? p.info : p.coral);
    g.setFont(monoFont(12.0f, true)); g.setColour(selected ? p.selInk : num);
    g.drawText(juce::String(row + 1), r.removeFromLeft(28), juce::Justification::centredLeft, false);
    g.setFont(monoFont(11.5f, false)); g.setColour(selected ? p.selInk : p.mu);
    g.drawText(juce::String(formatTimecode(it->tcStart + m.time, fps)), r.removeFromRight(100), juce::Justification::centredRight, false);
    r.removeFromRight(8);
    auto tag = r.removeFromRight(56);
    g.setFont(uiFont(10.5f)); g.setColour(selected ? p.selInk : p.mu);
    g.drawText(T(m.ignored ? "ignored" : (m.automatic ? "auto" : "by hand")), tag, juce::Justification::centredRight, false);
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

void MarkerList::listBoxItemClicked(int row, const juce::MouseEvent& e) {
    auto* it = lib.current();
    if (!it || row < 0 || row >= (int)it->markers.size()) return;
    if (e.mods.isAltDown()) { if (onDelete) onDelete(it->markers[(size_t)row].id); return; }
    if (onSelect) onSelect(it->markers[(size_t)row].id);   // a click on the selected row jumps again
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
        editor.setBounds(rb.withTrimmedLeft(38).withTrimmedRight(174).reduced(0, 2));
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
        for (auto& m : it->markers) if (m.id == id && t.isNotEmpty() && t.toStdString() != m.text) { m.text = t.toStdString(); m.edited = true; }
        if (onChanged) onChanged();
    }
    refresh();
}

bool MarkerList::keyPressed(const juce::KeyPress& k, juce::Component*) {
    if (k.getKeyCode() != juce::KeyPress::tabKey || editId < 0) return false;
    auto* it = lib.current();
    if (!it || it->markers.empty()) return false;
    int row = 0;
    for (int r = 0; r < (int)it->markers.size(); ++r) if (it->markers[(size_t)r].id == editId) row = r;
    const int n = (int)it->markers.size();
    const int next = (row + (k.getModifiers().isShiftDown() ? n - 1 : 1)) % n;
    const int nextId = it->markers[(size_t)next].id;
    commit(true);
    // after the commit has settled (it refreshes the list and gives the focus back): straight into the next text
    juce::MessageManager::callAsync([sp = juce::Component::SafePointer<MarkerList>(this), nextId] { if (sp) sp->edit(nextId); });
    return true;
}

void MarkerList::textEditorReturnKeyPressed(juce::TextEditor&) { commit(true); }
void MarkerList::textEditorEscapeKeyPressed(juce::TextEditor&) { commit(false); }
void MarkerList::textEditorFocusLost(juce::TextEditor&) { if (editId >= 0) commit(true); }

} // namespace mark
