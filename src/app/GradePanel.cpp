#include "GradePanel.h"
#include "History.h"
#include "Feedback.h"
#include "Texts.h"
#include "Lang.h"
#include "Panels.h"

namespace mark {

// ---------------------------------------------------------------------------------------------------------------------
SpellEditor::SpellEditor() {
    setMultiLine(true, true);
    setReturnKeyStartsNewLine(true);
    setScrollbarsShown(true);
    setFont(uiFont(12.5f));
    setIndents(8, 6);
    onTextChange = [this] { startTimer(450); if (onEdited) onEdited(); };
}

void SpellEditor::timerCallback() {
    stopTimer();
    ranges = spell::check(getText(), language ? language() : juce::String("en"));
    repaint();
    if (auto* p = getParentComponent()) p->repaint();   // the "possible typos" count
}

void SpellEditor::paintOverChildren(juce::Graphics& g) {
    TextEditor::paintOverChildren(g);
    if (ranges.isEmpty()) return;
    g.setColour(pal().failMark);
    for (auto r : ranges) {
        if (r.getEnd() > getTotalNumChars()) continue;
        for (auto box : getTextBounds(r)) {
            // a small wave under the word
            juce::Path p;
            const float y = (float)box.getBottom() - 1.0f, x0 = (float)box.getX(), x1 = (float)box.getRight();
            p.startNewSubPath(x0, y);
            bool up = true;
            for (float x = x0 + 2.0f; x <= x1; x += 2.0f, up = !up) p.lineTo(x, up ? y - 1.6f : y);
            g.strokePath(p, juce::PathStrokeType(1.1f));
        }
    }
}

void SpellEditor::addPopupMenuItems(juce::PopupMenu& m, const juce::MouseEvent* e) {
    menuSuggestions.clear();
    menuRange = {};
    if (e != nullptr) {
        const int idx = getTextIndexAt(e->getPosition());
        for (auto r : ranges)
            if (idx >= r.getStart() && idx <= r.getEnd()) {
                menuRange = r;
                menuSuggestions = spell::suggestions(getText().substring(r.getStart(), r.getEnd()), language ? language() : juce::String("en"));
                break;
            }
    }
    if (!menuRange.isEmpty()) {
        if (menuSuggestions.isEmpty()) m.addItem(9999, T("No suggestions"), false);
        for (int i = 0; i < menuSuggestions.size(); ++i) m.addItem(9000 + i, menuSuggestions[i]);
        m.addItem(9100, T("Learn spelling"));
        m.addSeparator();
    }
    TextEditor::addPopupMenuItems(m, e);
}

void SpellEditor::performPopupMenuAction(int id) {
    if (id >= 9000 && id < 9000 + menuSuggestions.size()) {
        setHighlightedRegion(menuRange);
        insertTextAtCaret(menuSuggestions[id - 9000]);
        return;
    }
    if (id == 9100) { spell::learn(getText().substring(menuRange.getStart(), menuRange.getEnd())); recheck(); return; }
    TextEditor::performPopupMenuAction(id);
}

// ---------------------------------------------------------------------------------------------------------------------
GradePanel::GradePanel(Library& l) : lib(l) {
    viewport.setViewedComponent(&content, false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(8);
    addAndMakeVisible(viewport);

    static const char* qcText[] = { N("Approved"), N("Notes"), N("Correction") };
    static const char* qcHint[] = { N("Approved: everything is there, the delivery rules are met"),
                                    N("Approved with notes: accepted, the notes are for next time"),
                                    N("Needs correction: not passed, a new submission is needed") };
    for (int i = 0; i < 3; ++i) {
        auto& b = content.qcButtons[i];
        b.setButtonText(T(qcText[i]));
        b.getProperties().set("hint", qcHint[i]);
        b.setWantsKeyboardFocus(false);
        b.setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
        b.onClick = [this, i] {
            Item* it = lib.current();
            if (!it || loading) return;
            it->qcChoice = it->qcChoice == i ? -1 : i;   // a second click goes back to MARK's suggestion
            changed();
        };
        content.addAndMakeVisible(b);
    }
    // Points mode: the total Bernd gives; empty = MARK's suggestion (shown grey). It overrides whatever MARK computed
    content.total.setInputRestrictions(5, "0123456789.,");
    content.total.setJustification(juce::Justification::centred);
    content.total.setFont(monoFont(14.0f));
    content.total.getProperties().set("hint", "Points for this submission · type your own value; empty = MARK's suggestion from the checks (grey)"_u);
    content.total.onTextChange = [this] {
        Item* it = lib.current();
        if (!it || loading) return;
        const juce::String t = content.total.getText().replaceCharacter(',', '.').trim();
        it->input.exercisePoints = t.isEmpty() ? -1.0 : t.getDoubleValue();
        seeAllCriteria(*it);   // the total covers every criterion: none is open any more
        changed();
    };
    content.total.onReturnKey = [this] {
        // Return confirms the total, also for criteria added after the review
        if (Item* it = lib.current(); it && !lib.openCriteria(*it).empty()) { seeAllCriteria(*it); changed(); refresh(); }
        if (onPointsDone) onPointsDone();
    };
    content.addAndMakeVisible(content.total);
    content.late.setInputRestrictions(2, "0123456789");
    content.late.setJustification(juce::Justification::centred);
    content.late.setFont(monoFont(12.5f));
    content.late.setTextToShowWhenEmpty("0", pal().mu);
    content.late.getProperties().set("hint", "Days late: the preset takes off a percentage per day (up to its maximum)");
    content.late.onTextChange = [this] { if (Item* it = lib.current(); it && !loading) { it->input.lateDays = content.late.getText().getIntValue(); changed(); } };
    content.addAndMakeVisible(content.late);
    content.waive.setClickingTogglesState(true);
    content.waive.setWantsKeyboardFocus(false);
    content.waive.getProperties().set("hint", "Waive the late penalty this time");
    content.waive.onClick = [this] { if (Item* it = lib.current(); it && !loading) { it->input.waiveLate = content.waive.getToggleState(); changed(); } };
    content.addAndMakeVisible(content.waive);
    content.callName.setFont(uiFont(12.5f));
    content.callName.getProperties().set("hint", "How the sheet addresses the student (\"Hello Lena,\"). Empty: the first name from Moodle. It is kept for the next exercises");
    content.callName.onTextChange = [this] {
        Item* it = lib.current();
        if (!it || loading) return;
        it->callName = content.callName.getText().trim().toStdString();
        saveCallName(*it, content.callName.getText());   // kept for the student's next exercises
        changed();
    };
    content.addAndMakeVisible(content.callName);
    content.comment.getProperties().set("hint", "Feedback for the student · misspelled words are underlined, right-click for suggestions"_u);
    content.comment.setTextToShowWhenEmpty(T("Your feedback for the student ..."), pal().mu);
    content.comment.language = [this] { return feedbackLanguage ? feedbackLanguage() : juce::String("en"); };
    content.comment.onEdited = [this] { if (Item* it = lib.current(); it && !loading) { it->comment = content.comment.getText().toStdString(); changed(); } };
    content.addAndMakeVisible(content.comment);
    content.fixTypos.getProperties().set("hint", "Corrects the typos in the feedback with the system's spelling (the autocorrection macOS uses), plus double spaces and capitals at sentence starts · Cmd+Z takes it back"_u);
    content.fixTypos.setWantsKeyboardFocus(false);
    content.fixTypos.onClick = [this] {
        auto& ed = content.comment;
        const juce::String lang = ed.language ? ed.language() : juce::String("en");
        int fixes = 0;
        const juce::String fixed = spell::autocorrect(ed.getText(), lang, fixes);
        if (fixes > 0 && fixed != ed.getText()) {
            // replaced as one typing step, so Cmd+Z brings the old text back
            ed.selectAll();
            ed.insertTextAtCaret(fixed);
            ed.recheck();
            if (ed.onEdited) ed.onEdited();
        }
        content.fixNote = fixes == 0 ? T("nothing to fix") : TF(fixes == 1 ? "{1} correction" : "{1} corrections", fixes);
        content.repaint();
        juce::Timer::callAfterDelay(4000, [sp = juce::Component::SafePointer<GradePanel>(this)] { if (sp) { sp->content.fixNote.clear(); sp->content.repaint(); } });
    };
    content.addAndMakeVisible(content.fixTypos);
    content.phrasesBtn.getProperties().set("hint", "Ready sentences for the feedback, grouped by criterion: a click puts one in at the cursor (edit them in Settings > Texts)"_u);
    content.phrasesBtn.setWantsKeyboardFocus(false);
    content.phrasesBtn.onClick = [this] { showPhrases(); };
    content.addAndMakeVisible(content.phrasesBtn);
    content.dictateBtn.getProperties().set("hint", "Dictate: speak your feedback, MARK writes it down at the cursor (on this computer, no internet). D; again: done"_u);
    content.dictateBtn.setWantsKeyboardFocus(false);
    content.dictateBtn.onClick = [this] { if (onDictate) onDictate(); };
    content.addAndMakeVisible(content.dictateBtn);
    getProperties().set("hint", "Grade · QC, points per criterion (empty = MARK's suggestion), late days, feedback text"_u);
}

void GradePanel::rebuildCriteria() {
    const Grading& g = lib.presets()[(size_t)lib.presetIndex()].grading;
    content.points.clear();
    for (size_t i = 0; i < g.criteria.size(); ++i) {
        auto* e = content.points.add(new juce::TextEditor());
        e->setInputRestrictions(5, "0123456789.,");
        e->setJustification(juce::Justification::centred);
        e->setFont(monoFont(12.5f));
        e->getProperties().set("hint", TF("{1}: points (empty = MARK's suggestion)", T(juce::String::fromUTF8(g.criteria[i].name.c_str()))));
        e->onTextChange = [this, i, e] {
            Item* it = lib.current();
            if (!it || loading) return;
            const Grading& gr = lib.presets()[(size_t)lib.presetIndex()].grading;
            alignPoints(gr, it->input);   // the entries in the order of the criteria shown
            if (i >= it->input.points.size()) return;
            const juce::String t = e->getText().replaceCharacter(',', '.').trim();
            it->input.points[i] = t.isEmpty() ? -1.0 : t.getDoubleValue();
            if (i < gr.criteria.size()) it->criteriaSeen.insert(gr.criteria[i].id);
            changed();
        };
        // Return: the next criterion; after the last one, the next file to review
        e->onReturnKey = [this, i] {
            // Return confirms the criterion (also MARK's suggestion): it is no longer open
            const Grading& gr = lib.presets()[(size_t)lib.presetIndex()].grading;
            if (Item* it = lib.current(); it && i < gr.criteria.size() && !it->criteriaSeen.count(gr.criteria[i].id)) {
                it->criteriaSeen.insert(gr.criteria[i].id);
                changed();
                refresh();
            }
            if ((int)i + 1 < content.points.size()) { content.points[(int)i + 1]->grabKeyboardFocus(); content.points[(int)i + 1]->selectAll(); }
            else if (onPointsDone) onPointsDone();
        };
        content.addAndMakeVisible(e);
    }
    criteriaFor = lib.presetIndex();
}

void GradePanel::refresh() {
    const auto& p = pal();
    if ((int)content.points.size() != (int)lib.presets()[(size_t)lib.presetIndex()].grading.criteria.size() || criteriaFor != lib.presetIndex()) rebuildCriteria();
    Item* it = lib.current();
    const bool ready = it && it->state == Item::State::Ready;
    // what this student got in the earlier exercises (the last two)
    {
        juce::String h;
        if (it) {
            const auto hs = historyOf(*it, exerciseName(lib));
            for (size_t k = 0; k < hs.size() && k < 2; ++k) {
                const auto& e = hs[k];
                h << (h.isEmpty() ? "" : "\n") << e.exercise << " (" << e.date.upToLastOccurrenceOf(".", false, false) << "): " << e.qc
                  << (e.result.isNotEmpty() ? " · "_u + e.result : juce::String());
                if (!e.issues.isEmpty()) h << " · "_u << e.issues.joinIntoString(", ");
            }
        }
        if (h != content.history) { content.history = h; resized(); content.resized(); content.repaint(); }   // (the size may stay the same)
    }
    loading = true;
    for (int i = 0; i < 3; ++i) {
        auto& b = content.qcButtons[i];
        const Verdict v = (Verdict)i;
        b.getProperties().set("fill", (juce::int64)verdictColour(v).getARGB());
        b.setToggleState(ready && it->qc() == v, juce::dontSendNotification);
        b.setEnabled(ready);
    }
    for (int i = 0; i < content.points.size(); ++i) {
        auto* e = content.points[i];
        const double given = ready && i < (int)it->input.points.size() ? it->input.points[(size_t)i] : -1.0;
        e->setText(given >= 0 ? juce::String(formatNumber(given, 2)) : juce::String(), false);
        // MARK's suggestion, dimmed: it counts until Bernd types a value. A criterion added after the review: "open"
        const bool open = ready && isOpen(*it, i);
        e->setTextToShowWhenEmpty(ready && i < (int)it->result.suggested.size() ? (open ? TF("open {1}", formatNumber(it->result.suggested[(size_t)i], 1))
                                                                                         : juce::String(formatNumber(it->result.suggested[(size_t)i], 1)))
                                                                                 : juce::String("-"), open ? p.warn : p.mu.withAlpha(0.6f));
        e->getProperties().set("hint", open ? TF("{1}: added after this review. Type the points, or Return takes MARK's suggestion", T(juce::String::fromUTF8(lib.presets()[(size_t)lib.presetIndex()].grading.criteria[(size_t)i].name.c_str())))
                                            : TF("{1}: points (empty = MARK's suggestion)", T(juce::String::fromUTF8(lib.presets()[(size_t)lib.presetIndex()].grading.criteria[(size_t)i].name.c_str()))));
        e->setEnabled(ready);
    }
    content.total.setText(ready && it->input.exercisePoints >= 0 ? juce::String(formatNumber(it->input.exercisePoints, 2)) : juce::String(), false);
    content.total.setTextToShowWhenEmpty(ready ? juce::String(formatNumber(it->result.suggestedExercisePoints, 2)) : juce::String("-"), p.mu.withAlpha(0.6f));
    content.total.setEnabled(ready);
    content.total.applyColourToAllText(pal().ink);
    content.late.setText(ready && it->input.lateDays > 0 ? juce::String(it->input.lateDays) : juce::String(), false);
    content.late.setEnabled(ready);
    content.waive.setToggleState(ready && it->input.waiveLate, juce::dontSendNotification);
    content.waive.setEnabled(ready);
    {   // the call name: shown when it differs from the first name; grey hint: the first name
        const juce::String first = ready ? juce::String::fromUTF8(it->firstName.c_str()) : juce::String();
        const juce::String call = ready ? greetingName(*it) : juce::String();
        content.callName.setTextToShowWhenEmpty(first.isNotEmpty() ? first : T("Name on the sheet"), p.mu.withAlpha(0.6f));
        content.callName.setText(call == first ? juce::String() : call, false);
        content.callName.setEnabled(ready);
        content.callName.applyColourToAllText(p.ink);
    }
    const juce::String text = ready ? juce::String::fromUTF8(it->comment.c_str()) : juce::String();
    if (content.comment.getText() != text) content.comment.setText(text, false);
    content.comment.setEnabled(ready);
    content.fixTypos.setEnabled(ready && spell::available());
    content.phrasesBtn.setEnabled(ready);
    content.dictateBtn.setEnabled(ready);
    content.comment.recheck();
    loading = false;
    for (auto* c : { (juce::TextEditor*)&content.late, (juce::TextEditor*)&content.comment }) c->applyFontToAllText(c == &content.late ? monoFont(12.5f) : uiFont(12.5f));
    // the text keeps the colour it was typed in: after a change of the look it gets the current one
    content.late.applyColourToAllText(pal().ink);
    content.comment.applyColourToAllText(pal().ink);
    for (auto* e : content.points) e->applyColourToAllText(pal().ink);
    resized();
    repaint();
    content.repaint();
}

void GradePanel::setVerdict(int i) {
    if (i >= 0 && i < 3 && content.qcButtons[i].isEnabled()) content.qcButtons[i].triggerClick();
}

bool GradePanel::startPoints(juce::juce_wchar digit) {
    Item* it = lib.current();
    if (!it || it->state != Item::State::Ready) return false;
    // Points mode: the total; grade mode: the first criterion without a value of its own
    juce::TextEditor* e = nullptr;
    if (content.pointsMode()) e = &content.total;
    else for (auto* p : content.points) if (p->isVisible() && p->getText().isEmpty()) { e = p; break; }
    if (!e && !content.points.isEmpty()) e = content.points.getFirst();
    if (!e || !e->isShowing()) return false;
    e->grabKeyboardFocus();
    e->setText(juce::String::charToString(digit), juce::sendNotification);
    e->moveCaretToEnd();
    viewport.setViewPosition(0, std::max(0, e->getY() - 40));
    return true;
}

void GradePanel::seeAllCriteria(Item& it) {
    for (const auto& c : lib.presets()[(size_t)lib.presetIndex()].grading.criteria) it.criteriaSeen.insert(c.id);
}

bool GradePanel::isOpen(const Item& it, int criterion) const {
    const auto o = lib.openCriteria(it);
    return std::find(o.begin(), o.end(), criterion) != o.end();
}

void GradePanel::changed() {
    if (Item* it = lib.current()) {
        if (!it->reviewed)   // the review begins: every criterion there now is seen
            for (const auto& c : lib.presets()[(size_t)lib.presetIndex()].grading.criteria) it->criteriaSeen.insert(c.id);
        it->reviewed = true;
        lib.reviewChanged(*it);
        // the QC buttons and the suggestions follow
        loading = true;
        for (int i = 0; i < 3; ++i) content.qcButtons[i].setToggleState(it->qc() == (Verdict)i, juce::dontSendNotification);
        for (int i = 0; i < content.points.size() && i < (int)it->result.suggested.size(); ++i) {
            const bool open = isOpen(*it, i);
            content.points[i]->setTextToShowWhenEmpty(open ? TF("open {1}", formatNumber(it->result.suggested[(size_t)i], 1)) : juce::String(formatNumber(it->result.suggested[(size_t)i], 1)),
                                                      open ? pal().warn : pal().mu.withAlpha(0.6f));
        }
        content.total.setTextToShowWhenEmpty(juce::String(formatNumber(it->result.suggestedExercisePoints, 2)), pal().mu.withAlpha(0.6f));
        loading = false;
    }
    content.repaint();
    if (onChanged) onChanged();
}

void GradePanel::resized() {
    viewport.setBounds(getLocalBounds().reduced(1, 1));
    const int w = viewport.getWidth() - (viewport.isVerticalScrollBarShown() ? viewport.getScrollBarThickness() : 0);
    content.setSize(w, std::max(viewport.getHeight(), content.preferredHeight(w)));
}

void GradePanel::paint(juce::Graphics&) {}

// ---------------------------------------------------------------------------------------------------------------------
bool GradePanel::Content::pointsMode() const {
    return owner.lib.presets()[(size_t)owner.lib.presetIndex()].grading.mode == Grading::Mode::Points;
}

int GradePanel::Content::preferredHeight(int) const {
    return (history.isEmpty() ? 0 : historyHeight()) + 12 + 22 + 32 + 22 + 14 + 22 + (pointsMode() ? 44 : points.size() * 36) + 6 + 36 + 14 + 76 + 14 + 36 + 30 + 150 + 36 + 12;
}

void GradePanel::Content::resized() {
    auto r = getLocalBounds().reduced(12, 0);
    r.removeFromTop(12);
    historyBox = history.isEmpty() ? juce::Rectangle<int>() : r.removeFromTop(historyHeight() - 8);
    if (!history.isEmpty()) r.removeFromTop(8);
    qcLabel = r.removeFromTop(22);
    auto row = r.removeFromTop(32);
    const int bw = row.getWidth() / 3;
    for (int i = 0; i < 3; ++i) qcButtons[i].setBounds(i < 2 ? row.removeFromLeft(bw) : row);
    qcNote = r.removeFromTop(22);
    r.removeFromTop(14);
    critLabel = r.removeFromTop(22);
    critRows.clear();
    const bool pm = pointsMode();
    total.setVisible(pm);
    totalRow = {};
    if (pm) {   // one total: [ 4 ] / 5
        totalRow = r.removeFromTop(44);
        auto right = totalRow.withTrimmedLeft(0).removeFromRight(118);
        total.setBounds(right.removeFromLeft(64).withSizeKeepingCentre(64, 32));
    }
    for (int i = 0; i < points.size(); ++i) {
        points[i]->setVisible(!pm);
        if (pm) continue;
        auto cr = r.removeFromTop(36);
        critRows.push_back(cr);
        auto right = cr.removeFromRight(118);
        points[i]->setBounds(right.removeFromLeft(64).withSizeKeepingCentre(64, 28));
    }
    r.removeFromTop(6);
    auto lr = r.removeFromTop(36);
    lateLabel = lr;
    auto lright = lr.removeFromRight(162);
    late.setBounds(lright.removeFromLeft(64).withSizeKeepingCentre(64, 28));
    lright.removeFromLeft(10);
    waive.setBounds(lright.removeFromLeft(88).withSizeKeepingCentre(88, 28));
    r.removeFromTop(14);
    resultBox = r.removeFromTop(76);
    r.removeFromTop(14);
    callLabel = r.removeFromTop(36);
    callName.setBounds(callLabel.removeFromRight(170).withSizeKeepingCentre(170, 28));
    commentLabel = r.removeFromTop(30);
    // the comment, and under it its two helpers (the label row keeps its room for "2 typos?")
    auto ed = r.withTrimmedBottom(12).withHeight(std::max(150, r.getHeight() - 12));
    auto tools = ed.removeFromBottom(30);
    ed.removeFromBottom(6);
    comment.setBounds(ed);
    // Phrases, Dictate, Fix typos: three in a row when there is room for them, else Dictate stays in the D key
    const int bw3 = std::min(110, (tools.getWidth() - 16) / 3);
    const bool three = bw3 >= 78;
    const int tw = three ? bw3 : 110;
    phrasesBtn.setBounds(tools.removeFromLeft(tw).withSizeKeepingCentre(tw, 26));
    fixTypos.setBounds(tools.removeFromRight(tw).withSizeKeepingCentre(tw, 26));
    if (three) dictateBtn.setBounds(tools.withSizeKeepingCentre(tw, 26));
    dictateBtn.setVisible(three);
}

void GradePanel::Content::paint(juce::Graphics& g) {
    const auto& p = pal();
    g.fillAll(p.pn);
    Library& lib = owner.lib;
    Item* it = lib.current();
    const bool ready = it && it->state == Item::State::Ready;
    auto label = [&](juce::Rectangle<int> r, const juce::String& t) { g.setFont(uiFont(12.5f, true)); g.setColour(p.ink); g.drawText(t, r, juce::Justification::centredLeft, true); };
    if (!history.isEmpty()) {   // earlier exercises: a quiet box at the top
        g.setColour(p.btn); g.fillRoundedRectangle(historyBox.toFloat(), 6.0f);
        auto hb = historyBox.reduced(10, 6);
        g.setFont(uiFont(11.0f, true)); g.setColour(p.mu);
        g.drawText(T("Earlier exercises"), hb.removeFromTop(16), juce::Justification::centredLeft, false);
        g.setFont(uiFont(11.5f)); g.setColour(p.ink);
        g.drawFittedText(history, hb, juce::Justification::topLeft, 6, 1.0f);   // wraps, never shrinks
    }
    label(qcLabel, T("Quality check"));
    g.setFont(uiFont(11.0f)); g.setColour(p.mu);
    if (ready) g.drawText(it->qcChoice < 0 ? T("MARK's suggestion from the checks · click to decide")
                                           : TF("Your decision · MARK suggested: {1}", juce::String::fromUTF8(verdictText(it->verdict))),
                          qcNote, juce::Justification::centredLeft, true);
    const Grading& gr = lib.presets()[(size_t)lib.presetIndex()].grading;
    {
        auto cl = critLabel;
        g.setFont(uiFont(11.0f)); g.setColour(p.mu);
        const juce::String note = T("grey = suggestion");
        const int nw = juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f), note) + 4;
        if (cl.getWidth() > nw + 140) g.drawText(note, cl.removeFromRight(nw), juce::Justification::centredRight, false);
        label(cl, T(gr.mode == Grading::Mode::Grade ? "Criteria · grade" : "Points"));
    }
    if (!totalRow.isEmpty()) {
        auto tr = totalRow;
        auto right = tr.removeFromRight(118);
        right.removeFromLeft(64);
        g.setFont(monoFont(13.0f, false)); g.setColour(p.mu);
        g.drawText("/ " + juce::String(formatNumber(gr.pointsMax)), right.withTrimmedLeft(8), juce::Justification::centredLeft, false);
        g.setFont(uiFont(12.5f)); g.setColour(p.ink);
        const juce::String what = ready && it->result.pointsGiven ? TF("Given · MARK: {1}", formatNumber(it->result.suggestedExercisePoints, 2))
                                                                   : T("MARK's suggestion");
        // criteria added after this review: named under it, until Bernd types the total or confirms it with Return
        juce::StringArray added;
        if (ready) for (int i : owner.lib.openCriteria(*it)) added.add(T(juce::String::fromUTF8(gr.criteria[(size_t)i].name.c_str())));
        if (added.isEmpty()) g.drawText(what, tr, juce::Justification::centredLeft, true);
        else {
            g.drawText(what, tr.removeFromTop(tr.getHeight() / 2).withTrimmedTop(2), juce::Justification::bottomLeft, true);
            g.setFont(uiFont(11.5f)); g.setColour(p.warn);
            g.drawText(TF("New: {1} · please check", added.joinIntoString(", ")), tr.withTrimmedBottom(2), juce::Justification::topLeft, true);
        }
    }
    for (size_t i = 0; i < critRows.size() && i < gr.criteria.size(); ++i) {
        auto cr = critRows[i];
        auto right = cr.removeFromRight(118);
        right.removeFromLeft(64);
        g.setFont(uiFont(12.5f)); g.setColour(p.ink);
        g.drawText(T(juce::String::fromUTF8(gr.criteria[i].name.c_str())), cr, juce::Justification::centredLeft, true);
        g.setFont(monoFont(12.0f, false)); g.setColour(p.mu);
        g.drawText("/ " + juce::String(formatNumber(gr.criteria[i].maxPoints)), right.withTrimmedLeft(8), juce::Justification::centredLeft, false);
    }
    {
        auto lr = lateLabel;
        lr.removeFromRight(162);
        g.setFont(uiFont(12.5f)); g.setColour(p.ink);
        g.drawText(T("Days late"), lr, juce::Justification::centredLeft, true);
    }
    {
        g.setFont(uiFont(12.5f)); g.setColour(p.ink);
        g.drawText(T("Salutation on the sheet"), callLabel, juce::Justification::centredLeft, true);
    }
    // the result
    g.setColour(p.tb); g.fillRoundedRectangle(resultBox.toFloat(), 8.0f);
    g.setColour(p.ln); g.drawRoundedRectangle(resultBox.toFloat().reduced(0.5f), 8.0f, 1.0f);
    if (ready) {
        const Result& res = it->result;
        auto in = resultBox.reduced(12, 8);
        auto top = in.removeFromTop(32);
        const juce::String pass = T(res.passed ? "Passed" : "Not passed");
        const float pw = (float)juce::GlyphArrangement::getStringWidthInt(uiFont(10.5f, true), pass) + 24.0f;
        drawChip(g, top.toFloat().removeFromRight(pw).withSizeKeepingCentre(pw, 22.0f), pass, res.passed ? p.pass : p.fail);
        top.removeFromRight((int)pw + 8);
        g.setFont(uiFont(19.0f, true)); g.setColour(p.ink);
        const juce::String big = gr.mode == Grading::Mode::Grade
            ? juce::String(res.grade) + "  " + juce::String::fromUTF8((german() ? res.gradeLabelDe : res.gradeLabelEn).c_str())
            : TF("{1} / {2} points", formatNumber(res.exercisePoints), formatNumber(gr.pointsMax));
        g.drawText(big, top, juce::Justification::centredLeft, true);
        // points: the percent of the points given; grade: of the criteria points
        juce::String sub = gr.mode == Grading::Mode::Points
            ? juce::String(formatNumber(res.percent)) + " %" + (" · "_u + TF("passed from {1}", formatNumber(gr.passPoints)))
            : juce::String(formatNumber(res.total)) + " / " + juce::String(formatNumber(res.totalMax)) + " = " + juce::String(formatNumber(res.percent)) + " %";
        if (res.latePenaltyPercent > 0) sub << "  " << TF("(late -{1} %)", formatNumber(res.latePenaltyPercent));
        if (!res.passed && !res.notPassedReasons.empty()) sub << " · "_u << juce::String(res.notPassedReasons[0]);
        g.setFont(uiFont(11.0f)); g.setColour(p.mu);
        g.drawText(sub, in, juce::Justification::centredLeft, true);
    }
    {
        auto cl = commentLabel;
        if (ready && (fixNote.isNotEmpty() || comment.misses() > 0)) {
            const juce::String t = fixNote.isNotEmpty() ? fixNote : TF(comment.misses() == 1 ? "{1} typo?" : "{1} typos?", comment.misses());
            g.setFont(uiFont(11.0f)); g.setColour(fixNote.isNotEmpty() ? p.mu : p.failMark);
            g.drawText(t, cl.removeFromRight(juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f), t) + 4), juce::Justification::centredRight, false);
            cl.removeFromRight(8);
        }
        label(cl, T("Feedback"));
    }
}

// the phrases menu: "General" first, then this preset's criteria in their order, then the other groups
void GradePanel::showPhrases() {
    const juce::String lang = feedbackLanguage ? feedbackLanguage() : juce::String("en");
    const auto& groups = phrases(lang);
    const int pi = lib.presetIndex();
    std::vector<const PhraseGroup*> order;
    auto add = [&](const PhraseGroup* g) { if (g && std::find(order.begin(), order.end(), g) == order.end()) order.push_back(g); };
    auto find = [&](const juce::String& name) -> const PhraseGroup* {
        for (auto& g : groups) if (sameGroup(g.name, name)) return &g;
        return nullptr;
    };
    add(find("General"));   // i18n: no (the group's key)
    if (pi >= 0 && pi < (int)lib.presets().size())
        for (auto& c : lib.presets()[(size_t)pi].grading.criteria) add(find(juce::String::fromUTF8(c.name.c_str())));
    for (auto& g : groups) add(&g);
    juce::PopupMenu m;
    std::vector<juce::String> texts;
    for (auto* g : order) {
        if (g->lines.isEmpty()) continue;
        m.addSectionHeader(g->name.equalsIgnoreCase("General") ? T("General") : g->name);   // i18n: no (Bernd's group names)
        for (auto& x : g->lines) {
            texts.push_back(x);
            m.addItem((int)texts.size(), x.length() > 90 ? x.substring(0, 87) + "..." : x);
        }
    }
    if (texts.empty()) m.addItem(-2, T("No phrases yet"), false);
    m.addSeparator();
    m.addItem(-1, T("Edit the phrases ..."));
    juce::Component::SafePointer<GradePanel> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&content.phrasesBtn), [self, texts](int r) {
        if (!self) return;
        if (r == -1) { if (self->onEditPhrases) self->onEditPhrases(); return; }
        if (r < 1 || r > (int)texts.size()) return;
        auto& ed = self->content.comment;
        // on a line of its own when the text so far does not end with a line break
        const juce::String before = ed.getText().substring(0, ed.getCaretPosition());
        juce::String ins = texts[(size_t)r - 1];
        if (before.isNotEmpty() && !before.endsWithChar('\n')) ins = (before.endsWithChar(' ') ? "" : " ") + ins;
        ed.grabKeyboardFocus();
        ed.insertTextAtCaret(ins);
        ed.recheck();
        if (ed.onEdited) ed.onEdited();
    });
}

} // namespace mark
