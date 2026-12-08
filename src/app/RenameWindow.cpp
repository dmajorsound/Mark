#include "RenameWindow.h"
#include "Lang.h"
#include "Theme.h"

namespace mark {

using RT = RenameRule::Type;

static juce::String typeName(RT t) {
    switch (t) {
        case RT::TrimStart: return T("Cut characters at the front");
        case RT::TrimEnd: return T("Cut characters at the end");
        case RT::RemoveMoodle: return T("Remove Moodle's name and ID");
        case RT::Replace: return T("Find and replace");
        case RT::Prefix: return T("Add text at the front");
        case RT::Suffix: return T("Add text at the end");
        case RT::Number: return T("Number the files");
        case RT::Schema: return T("Build the name from blocks");
    }
    return "";
}

// ---- templates on disk: <data folder>/rename_templates.json ----
juce::var rulesToVar(const std::vector<RenameRule>& rs) {
    juce::Array<juce::var> a;
    for (const auto& r : rs) {
        auto* o = new juce::DynamicObject();
        o->setProperty("type", (int)r.type); o->setProperty("count", r.count); o->setProperty("digits", r.digits);
        o->setProperty("atEnd", r.atEnd); o->setProperty("matchCase", r.matchCase); o->setProperty("wildcards", r.wildcards);
        o->setProperty("text", juce::String::fromUTF8(r.text.c_str())); o->setProperty("with", juce::String::fromUTF8(r.with.c_str()));
        o->setProperty("enabled", r.enabled);
        a.add(juce::var(o));
    }
    return a;
}

std::vector<RenameRule> rulesFromVar(const juce::var& v) {
    std::vector<RenameRule> out;
    if (auto* a = v.getArray())
        for (auto& e : *a) {
            RenameRule r;
            r.type = (RT)juce::jlimit(0, 7, (int)e["type"]);
            r.count = (int)e["count"]; r.digits = e.hasProperty("digits") ? (int)e["digits"] : 2;
            r.atEnd = (bool)e["atEnd"]; r.matchCase = (bool)e["matchCase"]; r.wildcards = (bool)e["wildcards"];
            r.text = e["text"].toString().toStdString(); r.with = e["with"].toString().toStdString();
            r.enabled = !e.hasProperty("enabled") || (bool)e["enabled"];
            out.push_back(r);
        }
    return out;
}

static juce::File tplFile() { return appDataFolder().getChildFile("rename_templates.json"); }

void RenameView::loadTemplates() {
    tpls.clear();
    const auto v = juce::JSON::parse(tplFile());
    if (auto* a = v["templates"].getArray())
        for (auto& t : *a) tpls.push_back({ t["name"].toString(), rulesFromVar(t["rules"]) });
    if (rules.empty()) rules = rulesFromVar(v["last"]);   // the rules of last time
    templates.clear(juce::dontSendNotification);
    templates.setTextWhenNothingSelected(T("Templates"));
    for (size_t i = 0; i < tpls.size(); ++i) templates.addItem(tpls[i].name, (int)i + 1);
    delTpl.setEnabled(false);
}

void RenameView::saveTemplates() {
    auto* o = new juce::DynamicObject();
    juce::Array<juce::var> a;
    for (auto& t : tpls) { auto* to = new juce::DynamicObject(); to->setProperty("name", t.name); to->setProperty("rules", rulesToVar(t.rules)); a.add(juce::var(to)); }
    o->setProperty("templates", a);
    o->setProperty("last", rulesToVar(rules));
    tplFile().replaceWithText(juce::JSON::toString(juce::var(o)));
}

void RenameView::applyTemplate(int i) {
    if (i < 0 || i >= (int)tpls.size()) return;
    rules = tpls[(size_t)i].rules;
    selected = rules.empty() ? -1 : 0;
    delTpl.setEnabled(true);
    rebuildEditor(); update();
}

// ---------------------------------------------------------------------------------------------------------------------
RenameView::RenameView(Library& l, std::vector<int> it) : lib(l), items(std::move(it)) {
    addAndMakeVisible(templates);
    templates.onChange = [this] { applyTemplate(templates.getSelectedId() - 1); };
    templates.getProperties().set("hint", "A saved set of rules, e.g. for one course's Moodle download");
    for (auto* b : { &saveTpl, &delTpl, &addBtn, &upBtn, &downBtn, &removeBtn, &undoBtn, &renameBtn, &closeBtn }) addAndMakeVisible(*b);
    renameBtn.getProperties().set("primary", true);
    saveTpl.onClick = [this] {
        auto* w = new juce::AlertWindow(T("Save as template"), T("Name of the template (e.g. \"Moodle, 3rd year\")"), juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor("name", templates.getText().isNotEmpty() ? templates.getText() : juce::String());
        w->addButton(T("Save"), 1, juce::KeyPress(juce::KeyPress::returnKey));
        w->addButton(T("Cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<RenameView> self(this);
        w->enterModalState(true, juce::ModalCallbackFunction::create([self, w](int r) {
            if (!self || r != 1) return;
            const auto name = w->getTextEditorContents("name").trim();
            if (name.isEmpty()) return;
            auto& ts = self->tpls;
            auto f = std::find_if(ts.begin(), ts.end(), [&](const Tpl& t) { return t.name == name; });
            if (f != ts.end()) f->rules = self->rules; else ts.push_back({ name, self->rules });
            self->saveTemplates();
            self->loadTemplates();
            for (size_t i = 0; i < ts.size(); ++i) if (ts[i].name == name) self->templates.setSelectedId((int)i + 1, juce::dontSendNotification);
            self->delTpl.setEnabled(true);
        }), true);
    };
    delTpl.onClick = [this] {
        const int i = templates.getSelectedId() - 1;
        if (i < 0 || i >= (int)tpls.size()) return;
        tpls.erase(tpls.begin() + i);
        saveTemplates(); loadTemplates();
    };
    addBtn.getProperties().set("hint", "Rules run from top to bottom; the preview shows the result at once");
    addBtn.onClick = [this] {
        juce::PopupMenu m;
        for (int t = 0; t <= 7; ++t) m.addItem(t + 1, typeName((RT)t));
        juce::Component::SafePointer<RenameView> self(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&addBtn), [self](int r) { if (self && r > 0) self->addRule((RT)(r - 1)); });
    };
    upBtn.onClick = [this] { if (selected > 0) { std::swap(rules[(size_t)selected], rules[(size_t)selected - 1]); --selected; rebuildEditor(); update(); } };
    downBtn.onClick = [this] { if (selected >= 0 && selected + 1 < (int)rules.size()) { std::swap(rules[(size_t)selected], rules[(size_t)selected + 1]); ++selected; rebuildEditor(); update(); } };
    removeBtn.onClick = [this] {
        if (selected < 0) return;
        rules.erase(rules.begin() + selected);
        selected = std::min(selected, (int)rules.size() - 1);
        rebuildEditor(); update();
    };
    renameBtn.onClick = [this] {
        juce::StringArray errors;
        const int n = lib.renameItems(items, rules, errors);
        messageIsError = !errors.isEmpty();
        message = errors.isEmpty() ? TF(n == 1 ? "{1} file renamed" : "{1} files renamed", n) : errors.joinIntoString(" · "_u) + T(" · nothing was renamed");
        saveTemplates();
        update();
    };
    undoBtn.onClick = [this] {
        juce::StringArray errors;
        const int n = lib.undoRename(errors);
        messageIsError = !errors.isEmpty();
        message = errors.isEmpty() ? TF(n == 1 ? "{1} file has its old name again" : "{1} files have their old names again", n) : errors.joinIntoString(" · "_u);
        update();
    };
    closeBtn.onClick = [this] { saveTemplates(); if (onClose) onClose(); };
    preview.setRowHeight(26);
    preview.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    addAndMakeVisible(preview);
    loadTemplates();
    selected = rules.empty() ? -1 : 0;
    rebuildEditor();
    update();
}

RenameView::~RenameView() { saveTemplates(); }

void RenameView::setItems(std::vector<int> it) { items = std::move(it); message.clear(); update(); }

void RenameView::addRule(RT t) {
    RenameRule r; r.type = t;
    if (t == RT::TrimStart || t == RT::TrimEnd) r.count = 4;
    if (t == RT::Number) { r.count = 1; r.digits = 2; r.text = "_"; }
    if (t == RT::Schema) r.text = "{last}_{first}_{name}";
    if (t == RT::Prefix || t == RT::Suffix) r.text = "_";
    rules.insert(rules.begin() + (selected + 1), r);
    selected = selected + 1;
    templates.setSelectedId(0, juce::dontSendNotification);
    rebuildEditor(); update();
}

void RenameView::update() {
    plans = lib.planRename(items, rules);
    changing = counters = empties = 0;
    for (auto& p : plans) { changing += p.changed; counters += p.collision; empties += p.empty; }
    renameBtn.setButtonText(changing ? TF(changing == 1 ? "Rename {1} file" : "Rename {1} files", changing) : T("Rename"));
    renameBtn.setEnabled(changing > 0);
    undoBtn.setEnabled(lib.canUndoRename());
    upBtn.setEnabled(selected > 0);
    downBtn.setEnabled(selected >= 0 && selected + 1 < (int)rules.size());
    removeBtn.setEnabled(selected >= 0);
    preview.updateContent();
    repaint();
}

// ---- the fields of the selected rule ----
void RenameView::rebuildEditor() {
    fields.clear();
    if (selected < 0 || selected >= (int)rules.size()) { resized(); return; }
    RenameRule* r = &rules[(size_t)selected];
    auto changed = [this] { templates.setSelectedId(0, juce::dontSendNotification); update(); };
    auto text = [&](const juce::String& label, std::string* target, const juce::String& hint) {
        auto* l = new juce::Label({}, label); fields.add(l); l->setFont(uiFont(12.5f)); l->setColour(juce::Label::textColourId, pal().mu);
        auto* e = new juce::TextEditor(); fields.add(e);
        e->setText(juce::String::fromUTF8(target->c_str()), false); e->setFont(uiFont(13.5f));
        e->getProperties().set("hint", hint);
        e->onTextChange = [e, target, changed] { *target = e->getText().toStdString(); changed(); };
    };
    auto number = [&](const juce::String& label, int* target, int lo, int hi) {
        auto* l = new juce::Label({}, label); fields.add(l); l->setFont(uiFont(12.5f)); l->setColour(juce::Label::textColourId, pal().mu);
        auto* e = new juce::TextEditor(); fields.add(e);
        e->setText(juce::String(*target), false); e->setFont(uiFont(13.5f)); e->setInputRestrictions(4, "0123456789");
        e->onTextChange = [e, target, lo, hi, changed] { *target = juce::jlimit(lo, hi, e->getText().getIntValue()); changed(); };
    };
    auto toggle = [&](const juce::String& label, bool* target) {
        auto* b = new juce::ToggleButton(label); fields.add(b);
        b->setToggleState(*target, juce::dontSendNotification);
        b->onClick = [b, target, changed] { *target = b->getToggleState(); changed(); };
    };
    switch (r->type) {
        case RT::TrimStart: case RT::TrimEnd: number(T("Characters"), &r->count, 0, 999); break;
        case RT::RemoveMoodle: {
            auto* l = new juce::Label({}, T("Takes away what Moodle puts in front of every file (\"Lena Huber_106181_assignsubmission_file_\"). MARK still knows the student."));
            fields.add(l);
            l->setFont(uiFont(12.5f)); l->setColour(juce::Label::textColourId, pal().mu); l->setMinimumHorizontalScale(1.0f);
            break;
        }
        case RT::Replace:
            text(T("Find"), &r->text, N("Text to find; with wildcards * is any text and ? one character"));
            text(T("Replace with"), &r->with, N("Empty: the found text is deleted"));
            toggle(T("Match case"), &r->matchCase);
            toggle(T("Wildcards * and ?"), &r->wildcards);
            break;
        case RT::Prefix: case RT::Suffix: text(T("Text"), &r->text, ""); break;
        case RT::Number:
            number(T("Start at"), &r->count, 0, 9999);
            number(T("Digits"), &r->digits, 1, 6);
            text(T("Separator"), &r->text, N("Between the number and the name, e.g. _ or -"));
            toggle(T("At the end"), &r->atEnd);
            break;
        case RT::Schema: {
            text(T("Pattern"), &r->text, N("Blocks: {last} {first} {id} {name} {n} {date} {folder}"));
            auto* ed = dynamic_cast<juce::TextEditor*>(fields.getLast());
            // the blocks as buttons: a click puts it at the cursor
            for (const char* blk : { "{last}", "{first}", "{id}", "{name}", "{n}", "{date}", "{folder}" }) {
                auto* b = new juce::TextButton(blk); fields.add(b);
                b->getProperties().set("blk", true);
                b->onClick = [ed, blk] { ed->insertTextAtCaret(blk); };
            }
            break;
        }
    }
    for (auto* c : fields) addAndMakeVisible(c);
    recolourTextEditors(*this);
    resized();
}

// ---- layout ----
juce::Rectangle<int> RenameView::rulesArea() const { return { 16, 64, 380, 34 * std::max(1, (int)rules.size()) + 8 }; }
juce::Rectangle<int> RenameView::editorArea() const {
    const auto r = rulesArea();
    return { r.getX(), r.getBottom() + 54, r.getWidth(), getHeight() - 70 - (r.getBottom() + 54) };
}

void RenameView::resized() {
    auto top = getLocalBounds().removeFromTop(56).reduced(16, 12);
    closeBtn.setBounds(top.removeFromRight(80));
    top.removeFromRight(16);
    delTpl.setBounds(top.removeFromRight(76)); top.removeFromRight(6);
    saveTpl.setBounds(top.removeFromRight(150)); top.removeFromRight(6);
    templates.setBounds(top.removeFromRight(240));
    const auto ra = rulesArea();
    auto row = juce::Rectangle<int>(ra.getX(), ra.getBottom() + 10, ra.getWidth(), 30);
    addBtn.setBounds(row.removeFromLeft(110)); row.removeFromLeft(10);
    removeBtn.setBounds(row.removeFromRight(82)); row.removeFromRight(6);
    downBtn.setBounds(row.removeFromRight(64)); row.removeFromRight(6);
    upBtn.setBounds(row.removeFromRight(56));
    // the selected rule's fields: label above, field below; toggles and block buttons in rows
    auto ed = editorArea().reduced(0, 28);
    int x = ed.getX(), y = ed.getY();
    for (int i = 0; i < fields.size(); ++i) {
        auto* c = fields[i];
        if (dynamic_cast<juce::Label*>(c)) {
            const bool longText = dynamic_cast<juce::Label*>(c)->getText().length() > 40;
            c->setBounds(ed.getX() - 4, y, ed.getWidth(), longText ? 58 : 20); y += longText ? 60 : 20; x = ed.getX();
        } else if (dynamic_cast<juce::TextEditor*>(c)) { c->setBounds(ed.getX(), y, ed.getWidth(), 30); y += 40; }
        else if (dynamic_cast<juce::ToggleButton*>(c)) { c->setBounds(ed.getX(), y, ed.getWidth(), 26); y += 30; }
        else {   // block buttons, side by side
            const int w = juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), dynamic_cast<juce::Button*>(c)->getButtonText()) + 22;
            if (x + w > ed.getRight()) { x = ed.getX(); y += 34; }
            c->setBounds(x, y, w, 28); x += w + 6;
            if (i + 1 == fields.size() || !dynamic_cast<juce::TextButton*>(fields[i + 1])) y += 34;
        }
    }
    // preview on the right
    auto pr = getLocalBounds().withTrimmedLeft(ra.getRight() + 20).withTrimmedTop(64).withTrimmedBottom(70).withTrimmedRight(16);
    preview.setBounds(pr.withTrimmedTop(30).reduced(1));
    auto bottom = getLocalBounds().removeFromBottom(56).reduced(16, 12);
    renameBtn.setBounds(bottom.removeFromRight(170));
    bottom.removeFromRight(10);
    undoBtn.setBounds(bottom.removeFromLeft(160));
}

void RenameView::paint(juce::Graphics& g) {
    const auto& p = pal();
    g.fillAll(p.bg);
    g.setColour(p.ink); g.setFont(uiFont(17.0f, true));
    // the title as wide as it is in MARK's language, the note right after it
    const juce::String title = T("Rename files");
    const int tw = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), title);
    g.drawText(title, 16, 12, tw + 4, 32, juce::Justification::centredLeft, false);
    g.setFont(uiFont(12.5f)); g.setColour(p.mu);
    g.drawText(TF((int)items.size() == 1 ? "{1} file · the names on disk change" : "{1} files · the names on disk change", (int)items.size()),
               16 + tw + 16, 12, std::max(0, templates.getX() - (16 + tw + 26)), 32, juce::Justification::centredLeft, true);
    // rules
    const auto ra = rulesArea();
    drawPanel(g, ra.toFloat(), p.pn, 8.0f);
    g.setFont(uiFont(12.5f, true)); g.setColour(p.mu);
    if (rules.empty()) g.drawText(T("No rules yet: Add rule"), ra.reduced(12, 0), juce::Justification::centredLeft, true);
    for (int i = 0; i < (int)rules.size(); ++i) {
        auto row = juce::Rectangle<int>(ra.getX() + 4, ra.getY() + 4 + i * 34, ra.getWidth() - 8, 32);
        if (i == selected) { g.setColour(p.sel); g.fillRoundedRectangle(row.toFloat(), 6.0f); }
        // the switch: on / off
        auto box = row.removeFromLeft(34).withSizeKeepingCentre(16, 16).toFloat();
        g.setColour(rules[(size_t)i].enabled ? p.accent : p.ln);
        if (rules[(size_t)i].enabled) g.fillRoundedRectangle(box, 4.0f); else g.drawRoundedRectangle(box, 4.0f, 1.5f);
        if (rules[(size_t)i].enabled) {   // a tick
            juce::Path t; t.startNewSubPath(box.getX() + 4, box.getCentreY()); t.lineTo(box.getX() + 7, box.getBottom() - 4.5f); t.lineTo(box.getRight() - 3.5f, box.getY() + 4);
            g.setColour(p.accentInk); g.strokePath(t, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour(i == selected ? p.selInk : (rules[(size_t)i].enabled ? p.ink : p.mu));
        g.setFont(uiFont(13.0f));
        g.drawText(juce::String(i + 1) + "  " + juce::String::fromUTF8(describe(rules[(size_t)i]).c_str()), row.withTrimmedRight(6), juce::Justification::centredLeft, true);
    }
    // editor heading
    const auto ed = editorArea();
    if (selected >= 0 && selected < (int)rules.size()) {
        g.setFont(uiFont(13.0f, true)); g.setColour(p.ink);
        g.drawText(typeName(rules[(size_t)selected].type), ed.withHeight(22), juce::Justification::centredLeft, true);
    }
    // preview
    auto pr = preview.getBounds().expanded(1).withTrimmedTop(-30);
    drawPanel(g, pr.toFloat(), p.pn, 8.0f);
    auto head = pr.removeFromTop(30).reduced(12, 0);
    g.setFont(uiFont(12.5f, true)); g.setColour(p.mu);
    g.drawText(T("Name now"), head.removeFromLeft(head.getWidth() / 2), juce::Justification::centredLeft, false);
    g.drawText(T("New name"), head, juce::Justification::centredLeft, false);
    // status at the bottom
    auto bottom = getLocalBounds().removeFromBottom(56).reduced(16, 12);
    bottom.removeFromLeft(176); bottom.removeFromRight(186);
    g.setFont(uiFont(12.5f));
    juce::String st = message.isNotEmpty() ? message
                    : TF("{1} of {2} names change", changing, (int)plans.size())
                      + (counters ? " · "_u + TF("{1} got a counter (same name)", counters) : juce::String())
                      + (empties ? " · "_u + TF("{1} would be empty: kept", empties) : juce::String());
    g.setColour(messageIsError ? p.fail : p.mu);
    g.drawFittedText(st, bottom, juce::Justification::centredLeft, 2, 1.0f);
}

void RenameView::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool) {
    if (row < 0 || row >= (int)plans.size()) return;
    const auto& p = pal();
    const auto& pl = plans[(size_t)row];
    if (row % 2) { g.setColour(p.zeb); g.fillRect(0, 0, w, h); }
    g.setFont(uiFont(13.0f));
    const int half = (w - 24) / 2;
    // a split mono set: the name of the set, its files keep their channel endings (.L.wav ...)
    const juce::String set = pl.parts > 0 ? " · "_u + TF("set of {1} files", pl.parts) : juce::String();
    g.setColour(pl.changed ? p.mu : p.ink);
    g.drawText(juce::String::fromUTF8(pl.from.c_str()) + set, 12, 0, half - 8, h, juce::Justification::centredLeft, true);
    g.setColour(pl.collision ? p.warn : pl.empty ? p.fail : pl.changed ? p.ink : p.mu);
    g.drawText(pl.changed ? juce::String::fromUTF8(pl.to.c_str()) + set : juce::String("unchanged"), 12 + half, 0, w - half - 24, h, juce::Justification::centredLeft, true);
}

void RenameView::mouseDown(const juce::MouseEvent& e) {
    const auto ra = rulesArea();
    if (!ra.contains(e.getPosition())) return;
    const int i = (e.y - ra.getY() - 4) / 34;
    if (i < 0 || i >= (int)rules.size()) return;
    if (e.x < ra.getX() + 38) { rules[(size_t)i].enabled = !rules[(size_t)i].enabled; update(); }
    if (i != selected) { selected = i; rebuildEditor(); update(); }
}

// ---------------------------------------------------------------------------------------------------------------------
RenameWindow::RenameWindow(Library& lib, std::vector<int> items) : juce::DocumentWindow(T("MARK Rename files"), pal().bg, closeButton) {
    setUsingNativeTitleBar(true);
    rv = new RenameView(lib, std::move(items));
    rv->onClose = [this] { setVisible(false); };
    setContentOwned(rv, false);
    setResizable(true, false);
    setResizeLimits(900, 560, 2400, 1600);
    centreWithSize(1100, 680);
}

} // namespace mark
