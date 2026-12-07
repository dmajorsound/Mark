#include "Settings.h"
#include "Panels.h"

namespace mark {

static juce::String u(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }
static std::string s8(const juce::String& s) { return s.toStdString(); }

// ---------------------------------------------------------------------------------------------------------------------
// JSON
juce::var presetToVar(const Preset& p) {
    auto* o = new juce::DynamicObject();
    o->setProperty("name", u(p.name));
    o->setProperty("sampleRate", p.sampleRate); o->setProperty("minBits", p.minBits); o->setProperty("channels", p.channels);
    o->setProperty("expectedLengthSec", p.expectedLengthSec); o->setProperty("lengthToleranceSec", p.lengthToleranceSec);
    o->setProperty("targetLufs", p.targetLufs); o->setProperty("passTolLu", p.passTolLu); o->setProperty("warnTolLu", p.warnTolLu);
    o->setProperty("truePeakMax", p.truePeakMax); o->setProperty("truePeakWarn", p.truePeakWarn);
    o->setProperty("realStereo", p.realStereo); o->setProperty("checkSilenceGaps", p.checkSilenceGaps);
    o->setProperty("surroundOrder", p.surroundOrder);
    o->setProperty("meCheck", p.meCheck); o->setProperty("meSensitivity", p.meSensitivity);
    o->setProperty("hintMarkers", p.hintMarkers);
    const Grading& g = p.grading;
    auto* go = new juce::DynamicObject();
    go->setProperty("mode", g.mode == Grading::Mode::Grade ? "grade" : "points");
    go->setProperty("pointsMax", g.pointsMax); go->setProperty("pointsRounding", g.pointsRounding);
    go->setProperty("passPercent", g.passPercent); go->setProperty("blockingFailFails", g.blockingFailFails);
    go->setProperty("minPercentPerCriterion", g.minPercentPerCriterion);
    go->setProperty("warnDeduct", g.warnDeduct); go->setProperty("failDeduct", g.failDeduct);
    go->setProperty("moodleGradeAs", g.moodleGradeAs);
    go->setProperty("latePercentPerDay", g.latePercentPerDay); go->setProperty("lateMaxPercent", g.lateMaxPercent);
    juce::Array<juce::var> cs;
    for (const auto& c : g.criteria) {
        auto* co = new juce::DynamicObject();
        co->setProperty("name", u(c.name)); co->setProperty("maxPoints", c.maxPoints);
        juce::Array<juce::var> ch; for (auto& k : c.checks) ch.add(u(k));
        co->setProperty("checks", ch);
        cs.add(juce::var(co));
    }
    go->setProperty("criteria", cs);
    o->setProperty("grading", juce::var(go));
    return juce::var(o);
}

Preset presetFromVar(const juce::var& v) {
    Preset p;
    auto num = [&](const juce::var& o, const char* k, double d) { return o.hasProperty(k) ? (double)o[k] : d; };
    p.name = s8(v["name"].toString());
    p.sampleRate = num(v, "sampleRate", p.sampleRate); p.minBits = (int)num(v, "minBits", p.minBits); p.channels = (int)num(v, "channels", p.channels);
    p.expectedLengthSec = num(v, "expectedLengthSec", 0); p.lengthToleranceSec = num(v, "lengthToleranceSec", 0);
    p.targetLufs = num(v, "targetLufs", p.targetLufs); p.passTolLu = num(v, "passTolLu", p.passTolLu); p.warnTolLu = num(v, "warnTolLu", p.warnTolLu);
    p.truePeakMax = num(v, "truePeakMax", p.truePeakMax); p.truePeakWarn = num(v, "truePeakWarn", p.truePeakWarn);
    if (v.hasProperty("realStereo")) p.realStereo = (bool)v["realStereo"];
    if (v.hasProperty("checkSilenceGaps")) p.checkSilenceGaps = (bool)v["checkSilenceGaps"];
    p.surroundOrder = (int)num(v, "surroundOrder", 1);
    if (v.hasProperty("meCheck")) p.meCheck = (bool)v["meCheck"];
    if (v.hasProperty("hintMarkers")) p.hintMarkers = (bool)v["hintMarkers"];
    p.meSensitivity = juce::jlimit(0, 2, (int)num(v, "meSensitivity", 1));
    const juce::var g = v["grading"];
    if (g.isObject()) {
        Grading& G = p.grading;
        G.mode = g["mode"].toString() == "points" ? Grading::Mode::Points : Grading::Mode::Grade;
        G.pointsMax = num(g, "pointsMax", G.pointsMax); G.pointsRounding = num(g, "pointsRounding", G.pointsRounding);
        G.passPercent = num(g, "passPercent", G.passPercent);
        if (g.hasProperty("blockingFailFails")) G.blockingFailFails = (bool)g["blockingFailFails"];
        G.minPercentPerCriterion = num(g, "minPercentPerCriterion", 0);
        G.warnDeduct = num(g, "warnDeduct", G.warnDeduct); G.failDeduct = num(g, "failDeduct", G.failDeduct);
        G.moodleGradeAs = (int)num(g, "moodleGradeAs", 0);
        G.latePercentPerDay = num(g, "latePercentPerDay", G.latePercentPerDay); G.lateMaxPercent = num(g, "lateMaxPercent", G.lateMaxPercent);
        if (auto* a = g["criteria"].getArray()) {
            G.criteria.clear();
            for (auto& c : *a) {
                Criterion cr; cr.name = s8(c["name"].toString()); cr.maxPoints = num(c, "maxPoints", 10);
                if (auto* ch = c["checks"].getArray()) for (auto& k : *ch) cr.checks.push_back(s8(k.toString()));
                G.criteria.push_back(cr);
            }
        }
    }
    return p;
}

juce::var scaleToVar(const GradeScale& s) {
    auto* o = new juce::DynamicObject();
    o->setProperty("name", u(s.name)); o->setProperty("roundPercentTo", s.roundPercentTo);
    juce::Array<juce::var> st;
    for (const auto& x : s.steps) {
        auto* so = new juce::DynamicObject();
        so->setProperty("grade", x.grade); so->setProperty("de", u(x.labelDe)); so->setProperty("en", u(x.labelEn));
        so->setProperty("min", x.minPercent); so->setProperty("passed", x.passed);
        st.add(juce::var(so));
    }
    o->setProperty("steps", st);
    return juce::var(o);
}

GradeScale scaleFromVar(const juce::var& v) {
    GradeScale s = GradeScale::austrian();
    if (!v.isObject()) return s;
    s.name = s8(v["name"].toString());
    s.roundPercentTo = v.hasProperty("roundPercentTo") ? (double)v["roundPercentTo"] : 1.0;
    if (auto* a = v["steps"].getArray()) {
        s.steps.clear();
        for (auto& x : *a) s.steps.push_back({ (int)x["grade"], s8(x["de"].toString()), s8(x["en"].toString()), (double)x["min"], (bool)x["passed"] });
    }
    if (s.steps.empty()) s = GradeScale::austrian();
    return s;
}

static juce::File presetsFile() { return appDataFolder().getChildFile("presets.json"); }

bool loadPresets(std::vector<Preset>& out) {
    const juce::File f = presetsFile();
    if (!f.existsAsFile()) return false;
    const juce::var v = juce::JSON::parse(f);
    auto* a = v["presets"].getArray();
    if (!a || a->isEmpty()) return false;
    out.clear();
    for (auto& p : *a) out.push_back(presetFromVar(p));
    return true;
}

void savePresets(const std::vector<Preset>& ps) {
    auto* o = new juce::DynamicObject();
    juce::Array<juce::var> a;
    for (const auto& p : ps) a.add(presetToVar(p));
    o->setProperty("presets", a);
    presetsFile().replaceWithText(juce::JSON::toString(juce::var(o)));
}

// ---------------------------------------------------------------------------------------------------------------------
// a page of labelled rows (label left, control right), with section titles; scrolls when it is taller than the window
namespace {

struct Form : juce::Component {
    struct Row { juce::String label, note; juce::Component* control = nullptr; int width = 200; bool section = false; };
    std::vector<Row> rows;
    juce::OwnedArray<juce::Component> owned;
    int labelW = 230;
    template <class C> C* own(C* c) { owned.add(c); addAndMakeVisible(c); return c; }
    void section(const juce::String& t) { rows.push_back({ t, {}, nullptr, 0, true }); }
    void row(const juce::String& label, juce::Component* c, int w, const juce::String& note = {}) { rows.push_back({ label, note, c, w, false }); }
    int heightFor() const { int h = 16; for (auto& r : rows) h += r.section ? 40 : 40; return h + 16; }
    void resized() override {
        int y = 16;
        for (auto& r : rows) {
            if (r.section) { y += 40; continue; }
            if (r.control) r.control->setBounds(24 + labelW, y + 4, std::min(r.width, getWidth() - labelW - 48), 30);
            y += 40;
        }
    }
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        int y = 16;
        for (auto& r : rows) {
            if (r.section) {
                g.setFont(uiFont(13.5f, true)); g.setColour(p.ink);
                g.drawText(r.label, 24, y + 10, getWidth() - 48, 26, juce::Justification::centredLeft, true);
                g.setColour(p.ln); g.fillRect(24, y + 37, getWidth() - 48, 1);
                y += 40; continue;
            }
            g.setFont(uiFont(12.5f)); g.setColour(p.ink);
            g.drawText(r.label, 24, y + 4, labelW - 12, 30, juce::Justification::centredLeft, true);
            if (r.note.isNotEmpty() && r.control) {
                const int x = r.control->getRight() + 12;
                g.setFont(uiFont(11.0f)); g.setColour(p.mu);
                g.drawText(r.note, x, y + 4, std::max(0, getWidth() - x - 24), 30, juce::Justification::centredLeft, true);
            }
            y += 40;
        }
    }
};

juce::TextEditor* textField(Form& f, const juce::String& value, std::function<void(const juce::String&)> onChange, bool mono = false) {
    auto* e = f.own(new juce::TextEditor());
    e->setFont(mono ? monoFont(12.5f) : uiFont(12.5f));
    e->setIndents(8, 6);
    e->setText(value, false);
    e->onTextChange = [e, onChange] { onChange(e->getText()); };
    return e;
}
juce::TextEditor* numberField(Form& f, double value, std::function<void(double)> onChange) {
    auto* e = textField(f, juce::String(formatNumber(value, 2)), [onChange](const juce::String& t) { onChange(t.replaceCharacter(',', '.').getDoubleValue()); }, true);
    e->setInputRestrictions(8, "-0123456789.,");
    e->setJustification(juce::Justification::centredRight);
    return e;
}
juce::ComboBox* choice(Form& f, const juce::StringArray& items, int selectedIndex, std::function<void(int)> onChange) {
    auto* c = f.own(new juce::ComboBox());
    c->addItemList(items, 1);
    c->setSelectedItemIndex(selectedIndex, juce::dontSendNotification);
    c->onChange = [c, onChange] { onChange(c->getSelectedItemIndex()); };
    return c;
}
juce::TextButton* toggle(Form& f, const juce::String& text, bool on, std::function<void(bool)> onChange) {
    auto* b = f.own(new juce::TextButton(text));
    b->setClickingTogglesState(true);
    b->setToggleState(on, juce::dontSendNotification);
    b->onClick = [b, onChange] { onChange(b->getToggleState()); };
    return b;
}

// ---- General ----
struct GeneralPage : juce::Component {
    Form form; juce::Viewport vp;
    explicit GeneralPage(SettingsHost& h) {
        form.section("Mode");
        form.row("MARK is used for", choice(form, { "Teaching (grades, Moodle, feedback sheets)", "Studio QC (masters, timecode, CSV)" }, h.getStudio() ? 1 : 0,
                                             [&h](int i) { h.setStudio(i == 1); }), 340);
        {
            auto* tcField = textField(form, juce::String(formatTimecode(h.getDefaultTc(), h.getFps())), [&h](const juce::String& t) {
                // HH:MM:SS:FF
                juce::StringArray p; p.addTokens(t, ":;.", ""); p.removeEmptyStrings();
                if (p.size() != 4) return;
                const double fps = h.getFps();
                h.setDefaultTc(p[0].getIntValue() * 3600.0 + p[1].getIntValue() * 60.0 + p[2].getIntValue() + p[3].getIntValue() / std::round(fps) * (std::round(fps) / fps));
            }, true);
            tcField->setInputRestrictions(11, "0123456789:;.");
            form.row("Start timecode", tcField, 160, "for files without a BWF time stamp, e.g. 01:00:00:00");
        }
        if (!h.getStudio()) {
        form.section("Feedback sheet");
        const juce::String lang = h.getFeedbackLang();
        form.row("Language of the feedback", choice(form, { "Deutsch", "English" }, lang == "de" ? 0 : 1, [&h](int i) { h.setFeedbackLang(i == 0 ? "de" : "en"); }), 200,
                 "also the spell check");
        form.row("Your name", textField(form, h.getTeacher(), [&h](const juce::String& t) { h.setTeacher(t); }), 300, "at the end of the sheet");
        form.row("Course", textField(form, h.getCourse(), [&h](const juce::String& t) { h.setCourse(t); }), 300, "e.g. Sound for Animation, WS 2026");
        }
        form.section("Display");
        const double fps = h.getFps();
        {
            static const double rates[] = { 23.976, 24.0, 25.0, 29.97, 30.0 };
            int sel = 2; for (int i = 0; i < 5; ++i) if (std::abs(fps - rates[i]) < 0.01) sel = i;
            form.row("Timecode frame rate", choice(form, { "23.976 fps", "24 fps", "25 fps", "29.97 fps (non-drop)", "30 fps" }, sel,
                                                    [&h](int i) { static const double r[] = { 23.976, 24.0, 25.0, 29.97, 30.0 }; h.setFps(r[i]); }), 200);
        }
        form.row("Look", choice(form, { "System", "Dark", "Light" }, h.getTheme(), [&h](int i) { h.setTheme(i); }), 200, "also: click the MARK icon");
        const float sc = h.getUiScale();
        form.row("Interface size", choice(form, { "100 %", "125 %", "150 %", "175 %", "200 %" }, juce::jlimit(0, 4, juce::roundToInt((sc - 1.0f) * 4.0f)),
                                          [&h](int i) { h.setUiScale(1.0f + 0.25f * (float)i); }), 200, "Cmd + / Cmd -");
        form.section("Data");
        auto* show = form.own(new juce::TextButton("Show the data folder"));
        show->onClick = [] { appDataFolder().revealToUser(); };
        form.row("Reviews, presets, sessions", show, 220, appDataFolder().getFullPathName());
        vp.setViewedComponent(&form, false); vp.setScrollBarsShown(true, false);
        addAndMakeVisible(vp);
    }
    void resized() override { vp.setBounds(getLocalBounds()); form.setSize(vp.getWidth() - 10, std::max(vp.getHeight(), form.heightFor())); }
};

// ---- Audio ----
struct AudioPage : juce::Component {
    std::unique_ptr<juce::AudioDeviceSelectorComponent> sel;
    explicit AudioPage(SettingsHost& h) {
        if (h.devices) {
            sel = std::make_unique<juce::AudioDeviceSelectorComponent>(*h.devices, 0, 0, 2, 8, false, false, true, false);
            addAndMakeVisible(*sel);
        }
    }
    void paint(juce::Graphics& g) override {
        if (sel) return;
        g.setFont(uiFont(12.5f)); g.setColour(pal().mu);
        g.drawText("No audio device here.", getLocalBounds().reduced(24), juce::Justification::topLeft, true);
    }
    void resized() override { if (sel) sel->setBounds(getLocalBounds().reduced(16, 12)); }
};

// ---- Grade scale ----
struct ScalePage : juce::Component {
    SettingsHost& h;
    GradeScale scale;
    juce::OwnedArray<juce::Component> fields;
    juce::TextButton reset { "Austrian 1-5 (standard)" };
    juce::ComboBox rounding;
    explicit ScalePage(SettingsHost& host) : h(host) {
        scale = h.lib->scale();
        reset.onClick = [this] { scale = GradeScale::austrian(); apply(); build(); };
        addAndMakeVisible(reset);
        rounding.addItemList({ "no rounding", "0.5 %", "1 %" }, 1);
        rounding.setSelectedItemIndex(scale.roundPercentTo <= 0 ? 0 : scale.roundPercentTo < 0.75 ? 1 : 2, juce::dontSendNotification);
        rounding.onChange = [this] { const int i = rounding.getSelectedItemIndex(); scale.roundPercentTo = i == 0 ? 0.0 : i == 1 ? 0.5 : 1.0; apply(); };
        rounding.getProperties().set("hint", "The percent is rounded before the grade is looked up");
        addAndMakeVisible(rounding);
        build();
    }
    void apply() { h.lib->setScale(scale); if (h.scaleChanged) h.scaleChanged(); }
    void build() {
        fields.clear();
        for (size_t i = 0; i < scale.steps.size(); ++i) {
            auto mk = [this](const juce::String& v, bool mono) {
                auto* e = new juce::TextEditor(); e->setFont(mono ? monoFont(12.5f) : uiFont(12.5f)); e->setIndents(8, 6); e->setText(v, false);
                if (mono) e->setJustification(juce::Justification::centredRight);
                fields.add(e); addAndMakeVisible(e); return e; };
            auto* de = mk(u(scale.steps[i].labelDe), false);
            auto* en = mk(u(scale.steps[i].labelEn), false);
            auto* mn = mk(juce::String(formatNumber(scale.steps[i].minPercent, 2)), true);
            mn->setInputRestrictions(6, "0123456789.,");
            auto* pass = new juce::TextButton(scale.steps[i].passed ? "Passed" : "Not passed"); pass->setClickingTogglesState(true); pass->setToggleState(scale.steps[i].passed, juce::dontSendNotification);
            fields.add(pass); addAndMakeVisible(pass);
            de->onTextChange = [this, i, de] { scale.steps[i].labelDe = s8(de->getText()); apply(); };
            en->onTextChange = [this, i, en] { scale.steps[i].labelEn = s8(en->getText()); apply(); };
            mn->onTextChange = [this, i, mn] { scale.steps[i].minPercent = mn->getText().replaceCharacter(',', '.').getDoubleValue(); apply(); };
            pass->onClick = [this, i, pass] { scale.steps[i].passed = pass->getToggleState(); pass->setButtonText(scale.steps[i].passed ? "Passed" : "Not passed"); apply(); };
        }
        resized(); repaint();
    }
    void resized() override {
        int y = 64;
        for (size_t i = 0; i < scale.steps.size(); ++i) {
            const int x = 24 + 70;
            fields[(int)i * 4 + 0]->setBounds(x, y, 180, 30);
            fields[(int)i * 4 + 1]->setBounds(x + 190, y, 180, 30);
            fields[(int)i * 4 + 2]->setBounds(x + 380, y, 80, 30);
            fields[(int)i * 4 + 3]->setBounds(x + 476, y, 110, 30);
            y += 40;
        }
        y += 14;
        rounding.setBounds(24 + 230, y, 160, 30);
        reset.setBounds(24, y + 50, 220, 32);
    }
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        g.setFont(uiFont(11.5f, true)); g.setColour(p.mu);
        const int x = 24 + 70;
        g.drawText("Grade", 24, 36, 60, 22, juce::Justification::centredLeft, false);
        g.drawText("German", x, 36, 180, 22, juce::Justification::centredLeft, false);
        g.drawText("English", x + 190, 36, 180, 22, juce::Justification::centredLeft, false);
        g.drawText("from %", x + 380, 36, 80, 22, juce::Justification::centredRight, false);
        g.setFont(uiFont(13.5f, true)); g.setColour(p.ink);
        g.drawText("Grade scale (kept in MARK for every exercise with grades)", 24, 8, getWidth() - 48, 24, juce::Justification::centredLeft, true);
        int y = 64;
        g.setFont(monoFont(14.0f, true));
        for (auto& s : scale.steps) { g.setColour(p.ink); g.drawText(juce::String(s.grade), 24, y, 60, 30, juce::Justification::centredLeft, false); y += 40; }
        y += 14;
        g.setFont(uiFont(12.5f)); g.setColour(p.ink);
        g.drawText("Round the percent first", 24, y, 220, 30, juce::Justification::centredLeft, false);
    }
};

// ---- Presets ----
struct PresetsPage : juce::Component, private juce::ListBoxModel {
    SettingsHost& h;
    std::vector<Preset> work;
    int current = 0;
    juce::ListBox list;
    juce::TextButton add { "New" }, dup { "Duplicate" }, del { "Delete" };
    Form* form = nullptr;
    std::unique_ptr<Form> formOwner;
    juce::Viewport vp;
    explicit PresetsPage(SettingsHost& host) : h(host) {
        work = h.lib->presets();
        current = h.lib->presetIndex();
        list.setModel(this); list.setRowHeight(32); list.setOutlineThickness(0);
        addAndMakeVisible(list);
        for (auto* b : { &add, &dup, &del }) addAndMakeVisible(*b);
        add.onClick = [this] { Preset p; p.name = "New exercise"; work.push_back(p); current = (int)work.size() - 1; changed(true); };
        dup.onClick = [this] { Preset p = work[(size_t)current]; p.name += " (copy)"; work.push_back(p); current = (int)work.size() - 1; changed(true); };
        del.onClick = [this] { if (work.size() <= 1) return; work.erase(work.begin() + current); current = std::max(0, current - 1); changed(true); };
        vp.setScrollBarsShown(true, false);
        addAndMakeVisible(vp);
        buildForm();
        list.updateContent(); list.selectRow(current);
    }
    void changed(bool rebuild) {
        savePresets(work);
        h.lib->setPresets(work, current);
        if (h.presetsChanged) h.presetsChanged();
        if (rebuild) { list.updateContent(); list.selectRow(current, false, true); buildForm(); }
        list.repaint();
    }
    int getNumRows() override { return (int)work.size(); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int hgt, bool sel) override {
        if (row < 0 || row >= (int)work.size()) return;
        const auto& p = pal();
        g.fillAll(sel ? p.sel : p.pn);
        g.setFont(uiFont(12.5f, sel)); g.setColour(sel ? p.selInk : p.ink);
        g.drawText(u(work[(size_t)row].name), 10, 0, w - 20, hgt, juce::Justification::centredLeft, true);
    }
    void selectedRowsChanged(int row) override { if (row >= 0 && row != current) { current = row; buildForm(); h.lib->setPresets(work, current); if (h.presetsChanged) h.presetsChanged(); } }

    void buildForm() {
        vp.setViewedComponent(nullptr, false);
        formOwner.reset();
        layouts.clear();
        rowChildren.clear();
        formOwner = std::make_unique<Form>();
        form = formOwner.get();
        form->labelW = 210;
        Preset* P = &work[(size_t)current];
        auto ch = [this] { changed(false); };
        form->section(h.getStudio() ? "Delivery spec" : "Exercise");
        form->row("Name", textField(*form, u(P->name), [this, P](const juce::String& t) { P->name = s8(t); savePresets(work); h.lib->setPresets(work, current); list.repaint(); if (h.presetsChanged) h.presetsChanged(); }), 320);
        form->section("Delivery");
        const int rateIdx = P->sampleRate <= 0 ? 0 : P->sampleRate < 46000 ? 1 : P->sampleRate < 90000 ? 2 : 3;
        form->row("Sample rate", choice(*form, { "any", "44.1 kHz", "48 kHz", "96 kHz" }, rateIdx, [P, ch](int i) { P->sampleRate = i == 0 ? 0.0 : i == 1 ? 44100.0 : i == 2 ? 48000.0 : 96000.0; ch(); }), 160);
        form->row("Bit depth at least", choice(*form, { "any", "16 bit", "24 bit", "32 bit" }, P->minBits <= 0 ? 0 : P->minBits <= 16 ? 1 : P->minBits <= 24 ? 2 : 3,
                                                [P, ch](int i) { P->minBits = i == 0 ? 0 : i == 1 ? 16 : i == 2 ? 24 : 32; ch(); }), 160);
        form->row("Channels", choice(*form, { "any", "Mono", "Stereo", "5.1" }, P->channels <= 0 ? 0 : P->channels == 1 ? 1 : P->channels == 2 ? 2 : 3,
                                      [P, ch](int i) { P->channels = i == 0 ? 0 : i == 1 ? 1 : i == 2 ? 2 : 6; ch(); }), 160);
        form->row("5.1 order (interleaved)", choice(*form, { "ITU-R BS.775 / SMPTE: L R C LFE Ls Rs", "Film / Pro Tools: L C R Ls Rs LFE" }, P->surroundOrder == 2 ? 1 : 0,
                                                     [P, ch](int i) { P->surroundOrder = i == 0 ? 1 : 2; ch(); }), 300, "detected and warned");
        form->row("Length (seconds)", numberField(*form, P->expectedLengthSec, [P, ch](double v) { P->expectedLengthSec = std::max(0.0, v); ch(); }), 110, "0 = not checked; WAV to the sample");
        form->section("Loudness");
        form->row("Target (LUFS)", numberField(*form, P->targetLufs, [P, ch](double v) { P->targetLufs = v; ch(); }), 110, "EBU R128 -23, ATSC -24, web -14");
        form->row("Pass within (LU)", numberField(*form, P->passTolLu, [P, ch](double v) { P->passTolLu = std::max(0.0, v); ch(); }), 110);
        form->row("Warn within (LU)", numberField(*form, P->warnTolLu, [P, ch](double v) { P->warnTolLu = std::max(0.0, v); ch(); }), 110, "beyond: fail");
        form->row("True peak at most (dBTP)", numberField(*form, P->truePeakMax, [P, ch](double v) { P->truePeakMax = v; ch(); }), 110);
        form->row("True peak warn up to (dBTP)", numberField(*form, P->truePeakWarn, [P, ch](double v) { P->truePeakWarn = v; ch(); }), 110, "beyond: fail");
        form->row("Mono as stereo", toggle(*form, "Flag it", P->realStereo, [P, ch](bool b) { P->realStereo = b; ch(); }), 110);
        form->row("Dropouts (digital silence)", toggle(*form, "Flag them", P->checkSilenceGaps, [P, ch](bool b) { P->checkSilenceGaps = b; ch(); }), 110);
        form->row("Hint markers", toggle(*form, "Set them", P->hintMarkers, [P, ch](bool b) { P->hintMarkers = b; ch(); }), 110,
                  "loudest moment, loud / quiet passages, silence at start / end, jumps");
        form->section("M&E (music & effects)");
        form->row("Dialogue search", toggle(*form, "Search for voices", P->meCheck, [P, ch](bool b) { P->meCheck = b; ch(); }), 160,
                  "Silero VAD, Demucs, Whisper");
        form->row("Strictness", choice(*form, { "Lenient: only clear sentences", "Normal: understandable words", "Strict: any voice, walla too" }, P->meSensitivity,
                                        [P, ch](int i) { P->meSensitivity = i; ch(); }), 300, "singing is always allowed");
        if (!h.getStudio()) {   // Studio QC: no grading
        Grading* G = &P->grading;
        form->section("Grading");
        form->row("Result", choice(*form, { "Grade (grade scale)", "Exercise points" }, G->mode == Grading::Mode::Grade ? 0 : 1,
                                    [G, ch](int i) { G->mode = i == 0 ? Grading::Mode::Grade : Grading::Mode::Points; ch(); }), 220);
        form->row("Grade in Moodle as", choice(*form, { "Grade name, German (Moodle scale)", "Grade name, English (Moodle scale)", "Grade number 1-5", "Percent" }, G->moodleGradeAs,
                                               [G, ch](int i) { G->moodleGradeAs = i; ch(); }), 300, "grade mode");
        form->row("Exercise points (maximum)", numberField(*form, G->pointsMax, [G, ch](double v) { G->pointsMax = std::max(0.5, v); ch(); }), 110, "points mode");
        form->row("Round points to", numberField(*form, G->pointsRounding, [G, ch](double v) { G->pointsRounding = std::max(0.0, v); ch(); }), 110, "e.g. 0.5");
        form->row("Pass from (%)", numberField(*form, G->passPercent, [G, ch](double v) { G->passPercent = juce::jlimit(0.0, 100.0, v); ch(); }), 110, "grades: only the limit 4 / 5 moves");
        form->row("Needs correction", toggle(*form, "= not passed", G->blockingFailFails, [G, ch](bool b) { G->blockingFailFails = b; ch(); }), 140);
        form->row("Suggestion: minus per WARN", numberField(*form, G->warnDeduct, [G, ch](double v) { G->warnDeduct = std::max(0.0, v); ch(); }), 110, "points in the criterion of the check");
        form->row("Suggestion: minus per FAIL", numberField(*form, G->failDeduct, [G, ch](double v) { G->failDeduct = std::max(0.0, v); ch(); }), 110);
        form->row("Late: minus per day (%)", numberField(*form, G->latePercentPerDay, [G, ch](double v) { G->latePercentPerDay = std::max(0.0, v); ch(); }), 110);
        form->row("Late: at most (%)", numberField(*form, G->lateMaxPercent, [G, ch](double v) { G->lateMaxPercent = std::max(0.0, v); ch(); }), 110);
        form->section("Criteria (points)");
        for (size_t i = 0; i < G->criteria.size(); ++i) {
            auto* row = form->own(new juce::Component());
            auto* name = new juce::TextEditor(); name->setFont(uiFont(12.5f)); name->setIndents(8, 6); name->setText(u(G->criteria[i].name), false);
            auto* pts = new juce::TextEditor(); pts->setFont(monoFont(12.5f)); pts->setIndents(8, 6); pts->setJustification(juce::Justification::centredRight);
            pts->setText(juce::String(formatNumber(G->criteria[i].maxPoints, 2)), false); pts->setInputRestrictions(6, "0123456789.,");
            auto* checks = new juce::TextButton("Machine checks"); checks->setClickingTogglesState(true); checks->setToggleState(!G->criteria[i].checks.empty(), juce::dontSendNotification);
            checks->getProperties().set("hint", "The automatic checks (loudness, true peak, clipping ...) take points off here");
            auto* rm = new juce::TextButton("Remove");
            for (auto* c : { (juce::Component*)name, (juce::Component*)pts, (juce::Component*)checks, (juce::Component*)rm }) row->addAndMakeVisible(c);
            struct Layout : juce::ComponentListener {
                juce::Component *a, *b, *c, *d;
                void componentMovedOrResized(juce::Component& r, bool, bool) override {
                    const int w = r.getWidth();
                    a->setBounds(0, 0, std::max(80, w - 70 - 150 - 90 - 30), 30);
                    b->setBounds(a->getRight() + 10, 0, 70, 30);
                    c->setBounds(b->getRight() + 10, 0, 150, 30);
                    d->setBounds(c->getRight() + 10, 0, 90, 30);
                }
            };
            auto* lay = new Layout(); lay->a = name; lay->b = pts; lay->c = checks; lay->d = rm;
            row->addComponentListener(lay);
            name->onTextChange = [G, i, name, ch] { G->criteria[i].name = s8(name->getText()); ch(); };
            pts->onTextChange = [G, i, pts, ch] { G->criteria[i].maxPoints = std::max(0.0, pts->getText().replaceCharacter(',', '.').getDoubleValue()); ch(); };
            checks->onClick = [G, i, checks, ch] {
                if (checks->getToggleState()) G->criteria[i].checks = { "rate", "bits", "channels", "length", "lufs", "tp", "clip", "gaps", "stereo", "phase", "layout", "lfe", "center", "surrounds", "front", "downmix", "data", "me" };
                else G->criteria[i].checks.clear();
                ch(); };
            rm->onClick = [this, G, i] { G->criteria.erase(G->criteria.begin() + (long)i); juce::MessageManager::callAsync([sp = juce::Component::SafePointer<PresetsPage>(this)] { if (sp) sp->changed(true); }); };
            form->row("Criterion " + juce::String((int)i + 1), row, 460);
            layouts.add(lay);
            rowChildren.add(name); rowChildren.add(pts); rowChildren.add(checks); rowChildren.add(rm);
        }
        auto* addC = form->own(new juce::TextButton("Add a criterion"));
        addC->onClick = [this, G] { G->criteria.push_back({ "New criterion", 10.0, {} }); juce::MessageManager::callAsync([sp = juce::Component::SafePointer<PresetsPage>(this)] { if (sp) sp->changed(true); }); };
        form->row("", addC, 170);
        }
        vp.setViewedComponent(form, false);
        resized();
    }
    juce::OwnedArray<juce::ComponentListener> layouts;
    juce::OwnedArray<juce::Component> rowChildren;
    ~PresetsPage() override { vp.setViewedComponent(nullptr, false); formOwner.reset(); }
    void resized() override {
        auto r = getLocalBounds().reduced(12);
        auto left = r.removeFromLeft(230);
        auto btns = left.removeFromBottom(32);
        left.removeFromBottom(8);
        list.setBounds(left);
        add.setBounds(btns.removeFromLeft(64)); btns.removeFromLeft(6);
        dup.setBounds(btns.removeFromLeft(90)); btns.removeFromLeft(6);
        del.setBounds(btns);
        r.removeFromLeft(10);
        vp.setBounds(r);
        if (form) form->setSize(vp.getWidth() - 10, std::max(vp.getHeight(), form->heightFor()));
    }
    void paint(juce::Graphics& g) override {
        auto r = getLocalBounds().reduced(12);
        g.setColour(pal().ln);
        g.drawRect(r.removeFromLeft(230).withTrimmedBottom(40).expanded(1), 1);
    }
};

struct SettingsContent : juce::Component {
    SettingsHost host;
    juce::TextButton tabs[4];
    std::unique_ptr<juce::Component> page;
    int current = -1;
    explicit SettingsContent(SettingsHost h) : host(std::move(h)) {
        auto orig = host.setStudio;
        host.setStudio = [this, orig](bool b) {
            if (orig) orig(b);
            juce::MessageManager::callAsync([sp = juce::Component::SafePointer<SettingsContent>(this)] {
                if (!sp) return;
                const int c = sp->current; sp->current = -1; sp->show(c);   // rebuild for the new mode
            });
        };
        static const char* names[] = { "General", "Audio", "Grade scale", "Presets" };
        for (int i = 0; i < 4; ++i) {
            tabs[i].setButtonText(names[i]);
            tabs[i].setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 3 ? juce::Button::ConnectedOnRight : 0));
            tabs[i].onClick = [this, i] { show(i); };
            addAndMakeVisible(tabs[i]);
        }
        setSize(980, 700);
    }
    bool studio() const { return host.getStudio && host.getStudio(); }
    void show(int i) {
        if (i == 2 && studio()) i = 0;   // no grade scale in Studio QC
        if (i == current) return;
        current = i;
        for (int k = 0; k < 4; ++k) tabs[k].setToggleState(k == i, juce::dontSendNotification);
        page.reset();
        if (i == 0) page = std::make_unique<GeneralPage>(host);
        else if (i == 1) page = std::make_unique<AudioPage>(host);
        else if (i == 2) page = std::make_unique<ScalePage>(host);
        else page = std::make_unique<PresetsPage>(host);
        addAndMakeVisible(*page);
        resized();
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(pal().pn);
        g.setColour(pal().ln); g.fillRect(0, 56, getWidth(), 1);
    }
    void resized() override {
        const bool st = studio();
        tabs[2].setVisible(!st);
        tabs[1].setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
        auto top = getLocalBounds().removeFromTop(56).withSizeKeepingCentre((st ? 3 : 4) * 120, 32);
        for (int k = 0; k < 4; ++k) if (tabs[k].isVisible()) tabs[k].setBounds(top.removeFromLeft(120));
        if (page) page->setBounds(getLocalBounds().withTrimmedTop(57));
    }
};

} // namespace

SettingsWindow::SettingsWindow(SettingsHost host, int pg) : juce::DocumentWindow("MARK Settings", pal().pn, closeButton) {
    setUsingNativeTitleBar(true);
    auto* c = new SettingsContent(std::move(host));
    setContentOwned(c, true);
    setResizable(true, false);
    setResizeLimits(820, 560, 2000, 1600);
    centreWithSize(980, 700);
    c->show(pg);
}

void SettingsWindow::showPage(int pg) {
    if (auto* c = dynamic_cast<SettingsContent*>(getContentComponent())) c->show(pg);
    setVisible(true);
    toFront(true);
}

} // namespace mark
