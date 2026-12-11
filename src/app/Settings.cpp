#include "Settings.h"
#include "Ocr.h"
#include "../core/Assignment.h"
#include "Texts.h"
#include "Lang.h"
#include "SheetEditor.h"
#include "Panels.h"

namespace mark {

static juce::String u(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }
static std::string s8(const juce::String& s) { return s.toStdString(); }

// ---------------------------------------------------------------------------------------------------------------------
// JSON
juce::var gradingToVar(const Grading& g) {
    auto* go = new juce::DynamicObject();
    go->setProperty("mode", g.mode == Grading::Mode::Grade ? "grade" : "points");
    go->setProperty("pointsMax", g.pointsMax); go->setProperty("pointsRounding", g.pointsRounding);
    go->setProperty("passPoints", g.passPoints);
    go->setProperty("passPercent", g.passPercent); go->setProperty("blockingFailFails", g.blockingFailFails);
    go->setProperty("minPercentPerCriterion", g.minPercentPerCriterion);
    go->setProperty("warnDeduct", g.warnDeduct); go->setProperty("failDeduct", g.failDeduct);
    go->setProperty("moodleGradeAs", g.moodleGradeAs);
    go->setProperty("latePercentPerDay", g.latePercentPerDay); go->setProperty("lateMaxPercent", g.lateMaxPercent);
    juce::Array<juce::var> cs;
    for (const auto& c : g.criteria) {
        auto* co = new juce::DynamicObject();
        co->setProperty("id", u(c.id)); co->setProperty("name", u(c.name)); co->setProperty("maxPoints", c.maxPoints);
        juce::Array<juce::var> ch; for (auto& k : c.checks) ch.add(u(k));
        co->setProperty("checks", ch);
        cs.add(juce::var(co));
    }
    go->setProperty("criteria", cs);
    return juce::var(go);
}

Grading gradingFromVar(const juce::var& g) {
    Grading G;
    auto num = [&](const juce::var& o, const char* k, double d) { return o.hasProperty(k) ? (double)o[k] : d; };
    G.mode = g["mode"].toString() == "points" ? Grading::Mode::Points : Grading::Mode::Grade;
    G.pointsMax = num(g, "pointsMax", G.pointsMax); G.pointsRounding = num(g, "pointsRounding", G.pointsRounding);
    G.passPercent = num(g, "passPercent", G.passPercent);
    G.passPoints = num(g, "passPoints", std::floor(G.pointsMax / 2.0) + 1.0);   // older presets: more than half
    if (g.hasProperty("blockingFailFails")) G.blockingFailFails = (bool)g["blockingFailFails"];
    G.minPercentPerCriterion = num(g, "minPercentPerCriterion", 0);
    G.warnDeduct = num(g, "warnDeduct", G.warnDeduct); G.failDeduct = num(g, "failDeduct", G.failDeduct);
    G.moodleGradeAs = (int)num(g, "moodleGradeAs", 0);
    G.latePercentPerDay = num(g, "latePercentPerDay", G.latePercentPerDay); G.lateMaxPercent = num(g, "lateMaxPercent", G.lateMaxPercent);
    if (auto* a = g["criteria"].getArray()) {
        G.criteria.clear();
        for (auto& c : *a) {
            Criterion cr; cr.id = s8(c["id"].toString()); cr.name = s8(c["name"].toString()); cr.maxPoints = num(c, "maxPoints", 10);
            if (auto* ch = c["checks"].getArray()) for (auto& k : *ch) cr.checks.push_back(s8(k.toString()));
            G.criteria.push_back(cr);
        }
    }
    ensureCriterionIds(G);   // presets from before the keys: "c1", "c2" ... (as their reviews counted)
    return G;
}

// ---- grading presets: saved gradings (mode, points, pass rule, deductions, criteria) to put into any exercise ----
static juce::File gradingPresetsFile() { return appDataFolder().getChildFile("grading_presets.json"); }
std::vector<std::pair<juce::String, Grading>> loadGradingPresets() {
    std::vector<std::pair<juce::String, Grading>> out;
    const juce::var v = juce::JSON::parse(gradingPresetsFile().loadFileAsString());
    if (auto* a = v.getArray())
        for (auto& e : *a) if (e["name"].toString().isNotEmpty()) out.push_back({ e["name"].toString(), gradingFromVar(e["grading"]) });
    if (out.empty()) out.push_back({ T("Standard: 5 points, passed from 3"), Grading::standard() });
    return out;
}
void saveGradingPresets(const std::vector<std::pair<juce::String, Grading>>& list) {
    juce::Array<juce::var> a;
    for (auto& [name, g] : list) {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", name);
        o->setProperty("grading", gradingToVar(g));
        a.add(juce::var(o));
    }
    gradingPresetsFile().replaceWithText(juce::JSON::toString(juce::var(a)));
}

// a preset menu grouped by folder: the presets without a folder first, then each folder under its heading
void fillPresetCombo(juce::ComboBox& c, const std::vector<Preset>& ps, bool withQuick) {
    c.clear(juce::dontSendNotification);
    std::vector<std::string> folders;
    for (const auto& p : ps) if (!p.folder.empty() && std::find(folders.begin(), folders.end(), p.folder) == folders.end()) folders.push_back(p.folder);
    std::sort(folders.begin(), folders.end());
    for (int i = 0; i < (int)ps.size(); ++i)
        if (ps[(size_t)i].folder.empty() && (withQuick || !ps[(size_t)i].quick)) c.addItem(T(u(ps[(size_t)i].name)), i + 1);
    for (const auto& f : folders) {
        c.addSectionHeading(u(f));
        for (int i = 0; i < (int)ps.size(); ++i)
            if (ps[(size_t)i].folder == f && (withQuick || !ps[(size_t)i].quick)) c.addItem(T(u(ps[(size_t)i].name)), i + 1);
    }
}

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
    o->setProperty("hintMarkers", p.hintMarkers); o->setProperty("loudnessHints", p.loudnessHints);
    o->setProperty("musicCheck", p.musicCheck); o->setProperty("senseCheck", p.senseCheck);
    o->setProperty("sheetAppendix", p.sheetAppendix);
    o->setProperty("material", p.material); o->setProperty("stereoFormat", p.stereoFormat); o->setProperty("dupPercent", p.dupPercent);
    o->setProperty("syncCheck", p.syncCheck); o->setProperty("syncTolFrames", p.syncTolFrames);
    o->setProperty("syncByReference", p.syncByReference); o->setProperty("syncByPop", p.syncByPop);
    o->setProperty("syncByTransients", p.syncByTransients); o->setProperty("syncByContent", p.syncByContent); o->setProperty("syncByAI", p.syncByAI);
    if (!p.assignment.empty()) o->setProperty("assignment", u(p.assignment));
    o->setProperty("grading", gradingToVar(p.grading));
    juce::Array<juce::var> off;
    for (auto& id : p.disabledChecks) off.add(juce::String(id));
    o->setProperty("disabledChecks", off);
    if (p.quick) { o->setProperty("quick", true); o->setProperty("quickVersion", p.quickVersion); }
    if (!p.folder.empty()) o->setProperty("folder", u(p.folder));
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
    p.loudnessHints = (bool)v["loudnessHints"];
    p.musicCheck = (bool)v["musicCheck"]; p.senseCheck = (bool)v["senseCheck"];
    if (v.hasProperty("sheetAppendix")) p.sheetAppendix = (bool)v["sheetAppendix"];
    p.meSensitivity = juce::jlimit(0, 2, (int)num(v, "meSensitivity", 1));
    p.material = juce::jlimit(0, 2, (int)num(v, "material", 0)); p.stereoFormat = juce::jlimit(0, 2, (int)num(v, "stereoFormat", 0));
    p.dupPercent = juce::jlimit(80.0, 100.0, num(v, "dupPercent", 80.0));
    p.syncCheck = (bool)v["syncCheck"]; p.syncTolFrames = juce::jlimit(0.5, 10.0, num(v, "syncTolFrames", 1.0));
    // the sync methods: on when the preset is older than the choice
    p.syncByReference = num(v, "syncByReference", 1.0) != 0.0; p.syncByPop = num(v, "syncByPop", 1.0) != 0.0;
    p.syncByTransients = num(v, "syncByTransients", 1.0) != 0.0; p.syncByContent = num(v, "syncByContent", 1.0) != 0.0;
    p.syncByAI = num(v, "syncByAI", 0.0) != 0.0;   // (off unless switched on)
    p.assignment = s8(v["assignment"].toString());
    if (v["grading"].isObject()) p.grading = gradingFromVar(v["grading"]);
    if (auto* off = v["disabledChecks"].getArray()) for (auto& x : *off) p.disabledChecks.push_back(x.toString().toStdString());
    p.quick = (bool)v["quick"]; p.quickVersion = (int)v["quickVersion"];
    p.folder = s8(v["folder"].toString());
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

// ---- the sample rates of the delivery rules (Start page and criteria window) ----
static const double kRates[] = { 0.0, 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 };
juce::StringArray sampleRateNames() { return { T("any"), T("44.1 kHz"), T("48 kHz"), T("88.2 kHz"), T("96 kHz"), T("176.4 kHz"), T("192 kHz") }; }
double sampleRateAt(int index) { return index >= 0 && index < (int)std::size(kRates) ? kRates[index] : 0.0; }
int sampleRateIndex(double rate) {
    if (rate <= 0) return 0;
    int best = 1;
    for (int i = 1; i < (int)std::size(kRates); ++i) if (std::abs(kRates[i] - rate) < std::abs(kRates[best] - rate)) best = i;
    return best;
}

// ---------------------------------------------------------------------------------------------------------------------
// a page of labelled rows (label left, control right), with section titles; scrolls when it is taller than the window
namespace {

struct Form : juce::Component {
    // help == true: a muted multi-line explanation over the full width, h px tall
    struct Row { juce::String label, note; juce::Component* control = nullptr; int width = 200; bool section = false; bool help = false; int h = 40; bool full = false; };
    std::vector<Row> rows;
    juce::OwnedArray<juce::Component> owned;
    int labelW = 230;
    template <class C> C* own(C* c) { owned.add(c); addAndMakeVisible(c); return c; }
    void section(const juce::String& t) { rows.push_back({ t, {}, nullptr, 0, true }); }
    void row(const juce::String& label, juce::Component* c, int w, const juce::String& note = {}) { rows.push_back({ label, note, c, w, false }); }
    // a control that is taller than one line (e.g. a grid of checkboxes); h = the row's height
    void tall(juce::Component* c, int h) { Row r; r.control = c; r.width = 100000; r.h = h; r.full = true; rows.push_back(r); }
    // explanation text below a section title; one entry per line, each line about 20 px
    void help(const juce::StringArray& lines) { Row r; r.label = lines.joinIntoString("\n"); r.help = true; r.h = 12 + 20 * lines.size(); rows.push_back(r); }
    int heightFor() const { int h = 16; for (auto& r : rows) h += r.h; return h + 16; }
    void resized() override {
        int y = 16;
        for (auto& r : rows) {
            if (r.section || r.help) { y += r.h; continue; }
            if (r.control && r.full) r.control->setBounds(24, y + 4, getWidth() - 48, r.h - 8);   // tall: full width
            else if (r.control) r.control->setBounds(24 + labelW, y + 4, std::min(r.width, getWidth() - labelW - 48), 30);
            y += r.h;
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
            if (r.help) {
                g.setFont(uiFont(12.0f)); g.setColour(p.mu);
                int ly = y + 8;
                for (auto& line : juce::StringArray::fromLines(r.label)) {
                    g.drawText(line, 24, ly, getWidth() - 48, 20, juce::Justification::centredLeft, true);
                    ly += 20;
                }
                y += r.h; continue;
            }
            g.setFont(uiFont(12.5f)); g.setColour(p.ink);
            g.drawText(r.label, 24, y + 4, labelW - 12, 30, juce::Justification::centredLeft, true);
            if (r.note.isNotEmpty() && r.control) {
                const int x = r.control->getRight() + 12;
                g.setFont(uiFont(11.0f)); g.setColour(p.mu);
                g.drawText(r.note, x, y + 4, std::max(0, getWidth() - x - 24), 30, juce::Justification::centredLeft, true);
            }
            y += r.h;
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

// several buttons in one row, each as wide as its text
struct ButtonRow : juce::Component {
    juce::OwnedArray<juce::TextButton> buttons;
    juce::TextButton* add(const juce::String& text, const juce::String& hint, std::function<void()> click) {
        auto* b = buttons.add(new juce::TextButton(text));
        b->getProperties().set("hint", hint);
        b->onClick = std::move(click);
        addAndMakeVisible(b);
        return b;
    }
    int widthNeeded() const { int w = 0; for (auto* b : buttons) w += juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), b->getButtonText()) + 30 + 8; return w; }
    void resized() override {
        int x = 0;
        for (auto* b : buttons) { const int w = juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), b->getButtonText()) + 30; b->setBounds(x, 0, w, getHeight()); x += w + 8; }
    }
};

// ---- General ----
struct GeneralPage : juce::Component {
    Form form; juce::Viewport vp;
    explicit GeneralPage(SettingsHost& h) {
        // the language of MARK: every window, the findings, the sheets and the reports (switches at once)
        form.section(T("Language"));
        form.row("Sprache / Language", choice(form, { "Deutsch", "English" }, h.getLanguage ? h.getLanguage() : 0,   // i18n: no (both names in their own language)
                                              [&h](int i) { if (h.setLanguage) h.setLanguage(i); }), 200, T("also the feedback sheets and the spell check"));
        form.section(T("Mode"));
        form.row(T("MARK is used for"), choice(form, { T("Teaching (grades, Moodle, feedback sheets)"), T("Studio QC (masters, timecode, CSV)") }, h.getStudio() ? 1 : 0,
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
            form.row(T("Start timecode"), tcField, 160, T("for files without a BWF time stamp, e.g. 01:00:00:00"));
        }
        if (!h.getStudio()) {
        form.section(T("Feedback sheet"));
        form.row(T("Your name"), textField(form, h.getTeacher(), [&h](const juce::String& t) { h.setTeacher(t); }), 300, T("at the end of the sheet"));
        form.row(T("Course"), textField(form, h.getCourse(), [&h](const juce::String& t) { h.setCourse(t); }), 300, T("e.g. Sound for Animation, WS 2026"));
        }
        form.section(T("Display"));
        const double fps = h.getFps();
        {
            static const double rates[] = { 23.976, 24.0, 25.0, 29.97, 30.0 };
            int sel = 2; for (int i = 0; i < 5; ++i) if (std::abs(fps - rates[i]) < 0.01) sel = i;
            form.row(T("Timecode frame rate"), choice(form, { T("23.976 fps"), T("24 fps"), T("25 fps"), T("29.97 fps (non-drop)"), T("30 fps") }, sel,
                                                    [&h](int i) { static const double r[] = { 23.976, 24.0, 25.0, 29.97, 30.0 }; h.setFps(r[i]); }), 200);
        }
        form.row(T("Look"), choice(form, { T("System"), T("Dark"), T("Light") }, h.getTheme(), [&h](int i) { h.setTheme(i); }), 200, T("also: click the MARK icon"));
        const float sc = h.getUiScale();
        form.row(T("Interface size"), choice(form, { "100 %", "125 %", "150 %", "175 %", "200 %" }, juce::jlimit(0, 4, juce::roundToInt((sc - 1.0f) * 4.0f)),
                                          [&h](int i) { h.setUiScale(1.0f + 0.25f * (float)i); }), 200, T("Cmd + / Cmd -"));
        form.section(T("Data"));
        // the data folder: reviews, presets, sessions, sheet layouts. Changing it moves everything there
        auto* data = form.own(new ButtonRow());
        data->add(T("Change ..."), T("Choose another folder (e.g. in your cloud or on a course drive). MARK moves all its data there and uses it from then on"), [&h] {
            auto fc = std::make_shared<juce::FileChooser>(T("Folder for reviews, presets and sessions"), appDataFolder().getParentDirectory());
            fc->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                            [&h, fc](const juce::FileChooser& c) {
                                const auto to = c.getResult();
                                if (to == juce::File()) return;
                                if (h.moveDataFolder) h.moveDataFolder(to);
                            });
        });
        data->add(T("Show"), T("Show the data folder in the Finder"), [] { appDataFolder().revealToUser(); });
        if (appDataFolder() != defaultDataFolder())
            data->add(T("Standard place"), T("Move the data back to the standard place (Application Support)"), [&h] { if (h.moveDataFolder) h.moveDataFolder(juce::File()); });
        form.row(T("Data folder"), data, data->widthNeeded(), appDataFolder().getFullPathName());
        // all settings in one file: to take them to another Mac, or to give colleagues the same presets and sheets
        auto* io = form.own(new ButtonRow());
        io->add(T("Export ..."), T("Save all settings, presets, texts, sheet layouts and the logo in one file, to use MARK on another computer"), [&h] { if (h.exportSettings) h.exportSettings(); });
        io->add(T("Import ..."), T("Load settings from a file exported by MARK (replaces the current settings)"), [&h] { if (h.importSettings) h.importSettings(); });
        form.row(T("Settings"), io, io->widthNeeded(), T("presets, grading, sheets, all options"));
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
        g.drawText(T("No audio device here."), getLocalBounds().reduced(24), juce::Justification::topLeft, true);
    }
    void resized() override { if (sel) sel->setBounds(getLocalBounds().reduced(16, 12)); }
};

// ---- Texts: the phrases for the feedback comment, why / how per check for the sheet (German and English) ----
struct TextsPage : juce::Component, private juce::Timer {
    juce::TextButton langDe { "Deutsch" }, langEn { "English" };   // i18n: no (language names)
    juce::TextEditor phrasesEd, helpEd;
    juce::TextButton resetPhrases { T("Back to the standard") }, resetHelp { T("Back to the standard") };
    juce::String lang = german() ? "de" : "en";
    bool loading = false, dirtyPhrases = false, dirtyHelp = false;
    explicit TextsPage(SettingsHost&) {
        for (auto* b : { &langDe, &langEn }) {
            b->setClickingTogglesState(false);
            addAndMakeVisible(*b);
        }
        langDe.setConnectedEdges(juce::Button::ConnectedOnRight); langEn.setConnectedEdges(juce::Button::ConnectedOnLeft);
        langDe.onClick = [this] { flush(); lang = "de"; load(); };
        langEn.onClick = [this] { flush(); lang = "en"; load(); };
        for (auto* e : { &phrasesEd, &helpEd }) {
            e->setMultiLine(true, true);
            e->setReturnKeyStartsNewLine(true);
            e->setScrollbarsShown(true);
            e->setFont(uiFont(12.5f));
            e->setIndents(10, 8);
            addAndMakeVisible(*e);
        }
        phrasesEd.onTextChange = [this] { if (!loading) { dirtyPhrases = true; startTimer(800); } };
        helpEd.onTextChange = [this] { if (!loading) { dirtyHelp = true; startTimer(800); } };
        resetPhrases.onClick = [this] { resetTexts(lang, true, false); load(); };
        resetHelp.onClick = [this] { resetTexts(lang, false, true); load(); };
        addAndMakeVisible(resetPhrases); addAndMakeVisible(resetHelp);
        load();
    }
    ~TextsPage() override { flush(); }
    void load() {
        loading = true;
        phrasesEd.setText(phrasesAsText(lang), false);
        helpEd.setText(helpAsText(lang), false);
        phrasesEd.setCaretPosition(0); helpEd.setCaretPosition(0);   // from the top
        loading = false;
        dirtyPhrases = dirtyHelp = false;
        langDe.setToggleState(lang == "de", juce::dontSendNotification);
        langEn.setToggleState(lang == "en", juce::dontSendNotification);
    }
    void flush() {
        stopTimer();
        if (dirtyPhrases) setPhrasesFromText(lang, phrasesEd.getText());
        if (dirtyHelp) setHelpFromText(lang, helpEd.getText());
        dirtyPhrases = dirtyHelp = false;
    }
    void timerCallback() override { flush(); }
    juce::Rectangle<int> colL, colR;
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        auto head = [&](juce::Rectangle<int> c, const juce::String& title, const juce::String& note) {
            g.setFont(uiFont(14.0f, true)); g.setColour(p.ink);
            g.drawText(title, c.removeFromTop(26), juce::Justification::centredLeft, true);
            g.setFont(uiFont(12.0f)); g.setColour(p.mu);
            g.drawFittedText(note, c.removeFromTop(36), juce::Justification::topLeft, 2);
        };
        head(colL, T("Phrases for the feedback"), T("[Group] starts a group: General or a criterion name as in the preset. Then one sentence per line. In the grading: Phrases."));
        head(colR, T("Why and how to fix it (on the sheet)"), T("[id] starts a check. \"Why:\" and \"How:\" are printed under each point of the feedback sheet."));
    }
    void resized() override {
        auto r = getLocalBounds().reduced(24, 14);
        auto top = r.removeFromTop(30);
        langDe.setBounds(top.removeFromLeft(96));
        langEn.setBounds(top.removeFromLeft(96));
        r.removeFromTop(14);
        colL = r.removeFromLeft((r.getWidth() - 24) * 2 / 5);
        r.removeFromLeft(24);
        colR = r;
        for (auto [c, ed, rs] : { std::tuple { colL, &phrasesEd, &resetPhrases }, std::tuple { colR, &helpEd, &resetHelp } }) {
            auto x = c.withTrimmedTop(66);
            rs->setBounds(x.removeFromBottom(30).removeFromLeft(180));
            x.removeFromBottom(10);
            ed->setBounds(x);
        }
    }
};

// ---- Grade scale ----
struct ScalePage : juce::Component {
    SettingsHost& h;
    GradeScale scale;
    juce::OwnedArray<juce::Component> fields;
    juce::TextButton reset { T("Austrian 1-5 (standard)") };
    juce::ComboBox rounding;
    explicit ScalePage(SettingsHost& host) : h(host) {
        scale = h.lib->scale();
        reset.onClick = [this] { scale = GradeScale::austrian(); apply(); build(); };
        addAndMakeVisible(reset);
        rounding.addItemList({ T("no rounding"), "0.5 %", "1 %" }, 1);
        rounding.setSelectedItemIndex(scale.roundPercentTo <= 0 ? 0 : scale.roundPercentTo < 0.75 ? 1 : 2, juce::dontSendNotification);
        rounding.onChange = [this] { const int i = rounding.getSelectedItemIndex(); scale.roundPercentTo = i == 0 ? 0.0 : i == 1 ? 0.5 : 1.0; apply(); };
        rounding.getProperties().set("hint", T("The percent is rounded before the grade is looked up"));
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
            auto* pass = new juce::TextButton(T(scale.steps[i].passed ? "Passed" : "Not passed")); pass->setClickingTogglesState(true); pass->setToggleState(scale.steps[i].passed, juce::dontSendNotification);
            fields.add(pass); addAndMakeVisible(pass);
            de->onTextChange = [this, i, de] { scale.steps[i].labelDe = s8(de->getText()); apply(); };
            en->onTextChange = [this, i, en] { scale.steps[i].labelEn = s8(en->getText()); apply(); };
            mn->onTextChange = [this, i, mn] { scale.steps[i].minPercent = mn->getText().replaceCharacter(',', '.').getDoubleValue(); apply(); };
            pass->onClick = [this, i, pass] { scale.steps[i].passed = pass->getToggleState(); pass->setButtonText(T(scale.steps[i].passed ? "Passed" : "Not passed")); apply(); };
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
        g.drawText(T("Grade"), 24, 36, 60, 22, juce::Justification::centredLeft, false);
        g.drawText(T("German"), x, 36, 180, 22, juce::Justification::centredLeft, false);
        g.drawText(T("English"), x + 190, 36, 180, 22, juce::Justification::centredLeft, false);
        g.drawText(T("from %"), x + 380, 36, 80, 22, juce::Justification::centredRight, false);
        g.setFont(uiFont(13.5f, true)); g.setColour(p.ink);
        g.drawText(T("Grade scale (kept in MARK for every exercise with grades)"), 24, 8, getWidth() - 48, 24, juce::Justification::centredLeft, true);
        int y = 64;
        g.setFont(monoFont(14.0f, true));
        for (auto& s : scale.steps) { g.setColour(p.ink); g.drawText(juce::String(s.grade), 24, y, 60, 30, juce::Justification::centredLeft, false); y += 40; }
        y += 14;
        g.setFont(uiFont(12.5f)); g.setColour(p.ink);
        g.drawText(T("Round the percent first"), 24, y, 220, 30, juce::Justification::centredLeft, false);
    }
};

// ---- Presets ----
struct PresetsPage : juce::Component, private juce::ListBoxModel {
    SettingsHost& h;
    std::vector<Preset> work;
    int current = 0;
    juce::ListBox list;
    juce::TextButton add { T("New") }, dup { T("Duplicate") }, del { T("Delete") };
    Form* form = nullptr;
    std::unique_ptr<Form> formOwner;
    juce::Viewport vp;
    bool single = false;            // the criteria window of the Start page: one preset, no list
    juce::StringArray draftLines;   // what the last reading of the assignment found
    std::shared_ptr<juce::FileChooser> chooser;
    explicit PresetsPage(SettingsHost& host, int only = -1) : h(host) {
        work = h.lib->presets();
        current = h.lib->presetIndex();
        if (only >= 0 && only < (int)work.size()) { current = only; single = true; }
        list.setModel(this); list.setRowHeight(32); list.setOutlineThickness(0);
        addAndMakeVisible(list);
        for (auto* b : { &add, &dup, &del }) addAndMakeVisible(*b);
        if (single) { list.setVisible(false); for (auto* b : { &add, &dup, &del }) b->setVisible(false); }
        add.onClick = [this] { Preset p; p.name = s8(T("New exercise")); work.push_back(p); current = (int)work.size() - 1; changed(true); };
        dup.onClick = [this] { Preset p = work[(size_t)current]; p.name = s8(T(u(p.name)) + T(" (copy)")); work.push_back(p); current = (int)work.size() - 1; changed(true); };
        del.onClick = [this] { if (work.size() <= 1) return; work.erase(work.begin() + current); current = std::max(0, current - 1); changed(true); };
        vp.setScrollBarsShown(true, false);
        addAndMakeVisible(vp);
        buildForm();
        list.updateContent(); list.selectRow(current);
    }
    // the presets changed elsewhere (the Start page): take them over
    void reload() {
        work = h.lib->presets();
        if (single) current = h.lib->presetIndex();   // the criteria window follows the selection of the Start page
        if (current >= (int)work.size()) current = (int)work.size() - 1;
        const auto pos = vp.getViewPosition();        // stay where Bernd was in the form
        buildForm();
        vp.setViewPosition(pos);
    }
    // reads the assignment text into the preset: delivery rules and criteria (a draft, everything stays editable)
    void readAssignment() {
        Preset* P = &work[(size_t)current];
        const AssignmentDraft d = parseAssignment(P->assignment);
        draftLines.clear();
        if (d.empty()) draftLines.add(T("Nothing found in the text: no format, loudness, length or points."));
        else { applyAssignment(d, *P); for (auto& f : d.found) draftLines.add(juce::String::fromUTF8(f.c_str())); }
        laterRebuild();
    }
    // saved now, the form built again a moment later (the control that asked is still running its callback)
    void laterRebuild() {
        changed(false);
        juce::Component::SafePointer<PresetsPage> sp(this);
        juce::MessageManager::callAsync([sp] {
            if (!sp) return;
            const auto pos = sp->vp.getViewPosition();
            sp->buildForm();
            sp->vp.setViewPosition(pos);
        });
    }
    void changed(bool rebuild) {
        savePresets(work);
        h.lib->setPresets(work, current);
        if (h.presetsChanged) h.presetsChanged();
        if (rebuild) { list.updateContent(); list.selectRow(current, false, true); buildForm(); }
        list.repaint();
    }
    // the list grouped by folder (presets without a folder first); the selected preset stays selected
    void sortByFolder() {
        const Preset* sel = &work[(size_t)current];
        std::vector<std::pair<int, Preset>> tagged;
        for (int i = 0; i < (int)work.size(); ++i) tagged.push_back({ i, work[(size_t)i] });
        const int selIndex = (int)(sel - work.data());
        std::stable_sort(tagged.begin(), tagged.end(), [](const auto& a, const auto& b) {
            if (a.second.quick != b.second.quick) return a.second.quick;
            return a.second.folder < b.second.folder;
        });
        work.clear();
        for (int i = 0; i < (int)tagged.size(); ++i) { if (tagged[(size_t)i].first == selIndex) current = i; work.push_back(tagged[(size_t)i].second); }
        list.updateContent(); list.selectRow(current, false, true);
    }
    int getNumRows() override { return (int)work.size(); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int hgt, bool sel) override {
        if (row < 0 || row >= (int)work.size()) return;
        const auto& p = pal();
        g.fillAll(sel ? p.sel : p.pn);
        g.setFont(uiFont(12.5f, sel)); g.setColour(sel ? p.selInk : p.ink);
        // the folder on the right (muted), a line above the first preset of each folder
        const juce::String folder = u(work[(size_t)row].folder);
        int fw = 0;
        if (folder.isNotEmpty()) {
            fw = std::min(w / 2, juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f), folder) + 12);
            g.setFont(uiFont(11.0f)); g.setColour(sel ? p.selInk.withAlpha(0.7f) : p.mu);
            g.drawText(folder, w - fw - 6, 0, fw, hgt, juce::Justification::centredRight, true);
        }
        if (row > 0 && work[(size_t)row].folder != work[(size_t)row - 1].folder) { g.setColour(p.ln); g.fillRect(8, 0, w - 16, 1); }
        g.setFont(uiFont(12.5f, sel)); g.setColour(sel ? p.selInk : p.ink);
        g.drawText(T(u(work[(size_t)row].name)), 10, 0, w - 20 - fw, hgt, juce::Justification::centredLeft, true);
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
        if (!h.getStudio()) {
            // the assignment as the students got it: MARK draws the rules and the criteria from it, Bernd corrects them below
            form->section(T("Assignment"));
            form->help({ T("Paste the assignment text from Moodle (or read a screenshot). MARK draws the delivery rules and the criteria from it."),
                         T("It is a first draft by rules of thumb: check every value below and change what is wrong.") });
            auto* ed = form->own(new juce::TextEditor());
            ed->setMultiLine(true); ed->setReturnKeyStartsNewLine(true); ed->setScrollbarsShown(true);
            ed->setFont(uiFont(12.5f)); ed->setIndents(8, 6);
            ed->setTextToShowWhenEmpty(T("Paste the assignment here ..."), pal().mu);
            ed->setText(juce::String::fromUTF8(P->assignment.c_str()), false);
            ed->onTextChange = [P, ed, ch] { P->assignment = ed->getText().toStdString(); ch(); };
            form->tall(ed, 130);
            auto* ab = form->own(new ButtonRow());
            ab->add(T("Read criteria from the text"), T("Fills the delivery rules and the criteria below from the assignment text (you can change everything afterwards)"), [this] { readAssignment(); });
            ab->add(T("Read a screenshot ..."), T("Text recognition on this computer: a screenshot of the assignment becomes text (Mac)"), [this, P] {
                chooser = std::make_shared<juce::FileChooser>(T("Screenshot of the assignment"), juce::File(), "*.png;*.jpg;*.jpeg;*.tif;*.tiff;*.heic;*.pdf");
                juce::Component::SafePointer<PresetsPage> self(this);
                chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self, P](const juce::FileChooser& fc) {
                    if (!self || fc.getResult() == juce::File()) return;
                    juce::String text, error;
                    if (!ocr::recognise(fc.getResult(), text, error)) { self->draftLines.clear(); self->draftLines.add(error); self->laterRebuild(); return; }
                    P->assignment = (juce::String::fromUTF8(P->assignment.c_str()).trim().isEmpty() ? text : juce::String::fromUTF8(P->assignment.c_str()).trim() + "\n" + text).toStdString();
                    self->readAssignment();
                });
            });
            form->row({}, ab, ab->widthNeeded());
            if (!draftLines.isEmpty()) {
                juce::StringArray lines; lines.add(T("Read from the assignment:"));
                for (auto& l : draftLines) lines.add("  " + l);
                form->help(lines);
            }
        }
        if (!(single && P->quick)) {
        form->section(T(h.getStudio() ? "Delivery spec" : "Exercise"));
        {
            // the folder: one of the existing ones or a new name (the list and the menus group by it)
            auto* fb = new juce::ComboBox();
            form->own(fb);
            fb->setEditableText(true);
            juce::StringArray folders;
            for (auto& x : work) if (!x.folder.empty()) folders.addIfNotAlreadyThere(u(x.folder));
            folders.sort(true);
            fb->addItemList(folders, 1);
            fb->setText(u(P->folder), juce::dontSendNotification);
            fb->setTextWhenNothingSelected(T("No folder"));
            fb->getProperties().set("hint", T("Folder of this preset (e.g. a class or a kind of delivery): choose one or type a new name"));
            fb->onChange = [this, P, fb] {
                const juce::String f = fb->getText().trim();
                if (u(P->folder) == f) return;
                P->folder = s8(f);
                sortByFolder();
                laterRebuild();
            };
            form->row(T("Folder"), fb, 240, T("groups the presets in the lists"));
        }
        form->row(T("Name"), textField(*form, T(u(P->name)), [this, P](const juce::String& t) { P->name = s8(t); savePresets(work); h.lib->setPresets(work, current); list.repaint(); if (h.presetsChanged) h.presetsChanged(); }), 320);
        }
        // what this preset evaluates: a parameter that is not active is not shown, sets no markers and costs no points
        form->section(T("Active parameters"));
        {
            static const std::vector<std::pair<const char*, std::vector<const char*>>> params = {
                { N("Sample rate"), { "rate" } }, { N("Bit depth"), { "bits" } }, { N("Channels"), { "channels" } }, { N("Length"), { "length" } },
                { N("Integrated loudness"), { "lufs" } }, { N("Loudness range"), { "lra" } }, { N("Max short-term"), { "stmax" } }, { N("True peak"), { "tp" } },
                { N("Clipping"), { "clip" } }, { N("Dropouts"), { "gaps" } }, { N("Stereo (mono as stereo)"), { "stereo" } }, { N("Stereo format (interleaved / multi-mono)"), { "stfmt" } }, { N("Correlation"), { "phase" } },
                { N("Copies (alike submissions)"), { "dup" } }, { N("Picture and REAPER session handed in"), { "picture", "session" } },
                { N("5.1: order, LFE, centre, surrounds, front, downmix"), { "layout", "lfe", "center", "surrounds", "front", "downmix" } },
                { N("Encoded streams (Dolby E, data)"), { "data" } } };
            // one checkbox per parameter, in columns: ticked = active (measured, shown, marked, graded)
            struct CheckGrid : juce::Component {
                juce::OwnedArray<juce::ToggleButton> boxes;
                void resized() override {
                    const int cols = boxes.size() == 1 ? 1 : 2, cw = cols == 1 ? std::min(getWidth(), 720) : std::min(480, getWidth() / cols);
                    for (int i = 0; i < boxes.size(); ++i) boxes[i]->setBounds((i % cols) * cw, (i / cols) * 32, cw - 12, 30);
                }
            };
            auto* grid = form->own(new CheckGrid());
            for (const auto& [label, ids] : params) {
                auto* b = grid->boxes.add(new juce::ToggleButton(T(label)));
                grid->addAndMakeVisible(b);
                b->setToggleState(!P->isDisabled(ids[0]), juce::dontSendNotification);
                b->getProperties().set("hint", T("Ticked: active (measured, shown in the findings and on the sheet, markers, points). Not ticked: left out completely."));
                auto idsCopy = ids;
                b->onClick = [b, P, idsCopy, ch] {
                    const bool on = b->getToggleState();
                    for (auto* id : idsCopy) {
                        auto it = std::find(P->disabledChecks.begin(), P->disabledChecks.end(), std::string(id));
                        if (on && it != P->disabledChecks.end()) P->disabledChecks.erase(it);
                        if (!on && it == P->disabledChecks.end()) P->disabledChecks.push_back(id);
                    }
                    ch();
                };
            }
            // rows for the widest case (2 columns) so nothing is cut off
            form->tall(grid, ((int)params.size() + 1) / 2 * 32 + 8);
            auto* all = form->own(new ButtonRow());
            all->add(T("All active"), T("Tick every parameter"), [this, P, ch] { P->disabledChecks.clear(); ch(); laterRebuild(); });
            all->add(T("None active"), T("Untick every parameter"), [this, P, ch] {
                P->disabledChecks = { "rate", "bits", "channels", "length", "lufs", "lra", "stmax", "tp", "clip", "gaps", "stereo", "stfmt", "phase", "sync", "syncpop", "session", "layout", "lfe", "center", "surrounds", "front", "downmix", "data" };
                ch(); laterRebuild(); });
            form->row("", all, 400);
            // extra analyses: off unless switched on (they take longer; hints only, no points off)
            form->help({ T("Extra analyses: hints as Info markers, they never take points off.") });
            auto* extra = form->own(new CheckGrid());
            auto addExtra = [&](const juce::String& text, const juce::String& hint, bool& flag) {
                auto* b = extra->boxes.add(new juce::ToggleButton(text));
                extra->addAndMakeVisible(b);
                b->setToggleState(flag, juce::dontSendNotification);
                b->getProperties().set("hint", hint);
                bool* f = &flag;
                b->onClick = [b, f, ch] { *f = b->getToggleState(); ch(); };
            };
            addExtra(T("Music cut (beat jumps, loop seam)"), T("Finds beats that jump at a cut and checks whether the music loops cleanly (beat, click, level at the seam)."), P->musicCheck);
            addExtra(T("Speech: sense and grammar (DE, EN)"), T("Whisper writes down every sentence, a small language model on this computer judges sense and grammar. Needs about 3 GB of models, downloaded once."), P->senseCheck);
            form->tall(extra, 40);
            // the feedback sheet: page 1 short (comment, what matters most, tips, points), page 2 all measurements
            auto* sheet = form->own(new CheckGrid());
            auto* ab = sheet->boxes.add(new juce::ToggleButton(T("Feedback sheet: appendix with all measurements (page 2)")));
            sheet->addAndMakeVisible(ab);
            ab->setToggleState(P->sheetAppendix, juce::dontSendNotification);
            ab->getProperties().set("hint", T("Page 1 stays short: your comment, what matters most (with why and how), your markers, the points. Page 2: every measurement."));
            ab->onClick = [ab, P, ch] { P->sheetAppendix = ab->getToggleState(); ch(); };
            form->tall(sheet, 40);
        }
        form->section(T("Delivery"));
        form->row(T("Sample rate"), choice(*form, sampleRateNames(), sampleRateIndex(P->sampleRate), [P, ch](int i) { P->sampleRate = sampleRateAt(i); ch(); }), 160,
                  T("only exactly this rate passes"));
        form->row(T("Bit depth at least"), choice(*form, { T("any"), T("16 bit"), T("24 bit"), T("32 bit") }, P->minBits <= 0 ? 0 : P->minBits <= 16 ? 1 : P->minBits <= 24 ? 2 : 3,
                                                [P, ch](int i) { P->minBits = i == 0 ? 0 : i == 1 ? 16 : i == 2 ? 24 : 32; ch(); }), 160);
        form->row(T("Channels"), choice(*form, { T("any"), T("Mono"), T("Stereo"), "5.1" }, P->channels <= 0 ? 0 : P->channels == 1 ? 1 : P->channels == 2 ? 2 : 3,
                                      [P, ch](int i) { P->channels = i == 0 ? 0 : i == 1 ? 1 : i == 2 ? 2 : 6; ch(); }), 160);
        form->row(T("5.1 order (interleaved)"), choice(*form, { T("ITU-R BS.775 / SMPTE: L R C LFE Ls Rs"), T("Film / Pro Tools: L C R Ls Rs LFE") }, P->surroundOrder == 2 ? 1 : 0,
                                                     [P, ch](int i) { P->surroundOrder = i == 0 ? 1 : 2; ch(); }), 300, T("detected and warned"));
        form->row(T("Stereo format"), choice(*form, { T("any"), T("interleaved (one file)"), T("multi-mono (L and R files)") }, P->stereoFormat, [P, ch](int i) { P->stereoFormat = i; ch(); }), 240);
        form->row(T("Handed in"), choice(*form, { T("Audio only"), T("Audio with picture"), T("Audio, REAPER session and picture") }, P->material, [P, ch](int i) { P->material = i; ch(); }), 300,
                  T("a missing session is flagged"));
        form->row(T("Length (seconds)"), numberField(*form, P->expectedLengthSec, [P, ch](double v) { P->expectedLengthSec = std::max(0.0, v); ch(); }), 110, T("0 = not checked; WAV to the sample"));
        form->section(T("Loudness"));
        form->row(T("Target (LUFS)"), numberField(*form, P->targetLufs, [P, ch](double v) { P->targetLufs = v; ch(); }), 110, T("EBU R128 -23, ATSC -24, web -14"));
        form->row(T("Pass within (LU)"), numberField(*form, P->passTolLu, [P, ch](double v) { P->passTolLu = std::max(0.0, v); ch(); }), 110);
        form->row(T("Warn within (LU)"), numberField(*form, P->warnTolLu, [P, ch](double v) { P->warnTolLu = std::max(0.0, v); ch(); }), 110, T("beyond: fail"));
        form->row(T("True peak at most (dBTP)"), numberField(*form, P->truePeakMax, [P, ch](double v) { P->truePeakMax = v; ch(); }), 110);
        form->row(T("True peak warn up to (dBTP)"), numberField(*form, P->truePeakWarn, [P, ch](double v) { P->truePeakWarn = v; ch(); }), 110, T("beyond: fail"));
        form->row(T("Mono as stereo"), toggle(*form, T("Flag it"), P->realStereo, [P, ch](bool b) { P->realStereo = b; ch(); }), 110);
        form->row(T("Dropouts (digital silence)"), toggle(*form, T("Flag it"), P->checkSilenceGaps, [P, ch](bool b) { P->checkSilenceGaps = b; ch(); }), 110);
        form->row(T("Hint markers"), toggle(*form, T("Set them"), P->hintMarkers, [P, ch](bool b) { P->hintMarkers = b; ch(); }), 110,
                  T("loudest moment, highest true peak, silence at start / end"));
        form->row(T("Loudness markers"), toggle(*form, T("Set them"), P->loudnessHints, [P, ch](bool b) { P->loudnessHints = b; ch(); }), 110,
                  T("loud / quiet passages, loudness jumps and drops: for mixing exercises"));
        form->section(T("Copies and sync"));
        form->row(T("Report copies from (%)"), numberField(*form, P->dupPercent, [P, ch](double v) { P->dupPercent = juce::jlimit(80.0, 100.0, v); ch(); }), 110, T("80-100; 100 = only identical audio"));
        form->row(T("Sync to picture"), toggle(*form, T("Check it"), P->syncCheck, [P, ch](bool b) { P->syncCheck = b; ch(); }), 140);
        {
            // what the sync is judged by: one switch per method
            auto* by = form->own(new ButtonRow());
            auto method = [by, ch](const juce::String& text, const juce::String& hint, bool& flag) {
                auto* b = by->add(text, hint, {});
                b->setClickingTogglesState(true);
                b->setToggleState(flag, juce::dontSendNotification);
                b->onClick = [b, &flag, ch] { flag = b->getToggleState(); ch(); };
            };
            method(T("Reference"), T("The whole sound against the reference mix or the guide track of the exercise video"), P->syncByReference);
            method(T("2-pop"), T("The 2-pop against the flash frame"), P->syncByPop);
            method(T("Transients"), T("Hints: cuts in the picture against the transients of the sound"), P->syncByTransients);
            method(T("Movement"), T("Hints: hits and sudden movements in the picture against the sound"), P->syncByContent);
            method(T("AI picture"), T("Hints: the Mac recognises what the picture shows and what is heard, and marks things without a fitting sound (takes longer)"), P->syncByAI);
            form->row(T("Sync judged by"), by, by->widthNeeded(), T("last three: hints"));
        }
        form->row(T("Sync: pass within (frames)"), numberField(*form, P->syncTolFrames, [P, ch](double v) { P->syncTolFrames = juce::jlimit(0.5, 10.0, v); ch(); }), 110, T("warn up to twice that; beyond: fail"));
        form->section(T("M&E (music & effects)"));
        form->row(T("Dialogue search"), toggle(*form, T("Search for voices"), P->meCheck, [P, ch](bool b) { P->meCheck = b; ch(); }), 160,
                  T("Silero VAD, Demucs, Whisper"));
        form->row(T("Strictness"), choice(*form, { T("Lenient: only clear sentences"), T("Normal: understandable words"), T("Strict: any voice, walla too") }, P->meSensitivity,
                                        [P, ch](int i) { P->meSensitivity = i; ch(); }), 300, T("singing is always allowed"));
        if (!h.getStudio()) {   // Studio QC: no grading
        Grading* G = &P->grading;
        form->section(T("Grade"));
        // a saved grading into this exercise, or this exercise's grading saved under a name
        {
            auto gp = loadGradingPresets();
            juce::StringArray names; names.add(T("Load a grading preset ...")); for (auto& e : gp) names.add(e.first);
            auto* pick = choice(*form, names, 0, [this, G, gp](int i) {
                if (i <= 0 || i > (int)gp.size()) return;
                *G = gp[(size_t)i - 1].second;
                laterRebuild();
            });
            pick->getProperties().set("hint", T("Put a saved grading (points, pass rule, deductions, criteria) into this exercise"));
            form->row(T("Grading preset"), pick, 300);
            auto* gb = form->own(new ButtonRow());
            gb->add(T("Save as ..."), T("Save this exercise's grading as a preset for other exercises"), [this, G] {
                auto* w = new juce::AlertWindow(T("Save grading preset"), T("Name of the grading preset"), juce::MessageBoxIconType::NoIcon, this);
                w->addTextEditor("name", TF("{1} points", formatNumber(G->pointsMax)));
                w->addButton(T("Save"), 1, juce::KeyPress(juce::KeyPress::returnKey));
                w->addButton(T("Cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
                juce::Component::SafePointer<juce::Component> self(this);
                w->enterModalState(true, juce::ModalCallbackFunction::create([this, self, w, G](int r) {
                    if (!self || r != 1) return;
                    const auto name = w->getTextEditorContents("name").trim();
                    if (name.isEmpty()) return;
                    auto list = loadGradingPresets();
                    bool found = false;
                    for (auto& e : list) if (e.first == name) { e.second = *G; found = true; }   // same name: replaced
                    if (!found) list.push_back({ name, *G });
                    saveGradingPresets(list);
                    laterRebuild();
                }), true);
            });
            gb->add(T("Delete ..."), T("Delete a saved grading preset"), [this] {
                auto list = loadGradingPresets();
                juce::PopupMenu m;
                for (size_t i = 0; i < list.size(); ++i) m.addItem((int)i + 1, list[i].first);
                juce::Component::SafePointer<juce::Component> self(this);
                m.showMenuAsync(juce::PopupMenu::Options(), [this, self, list](int r) mutable {
                    if (!self || r <= 0 || r > (int)list.size()) return;
                    list.erase(list.begin() + (r - 1));
                    saveGradingPresets(list);
                    laterRebuild();
                });
            });
            form->row({}, gb, gb->widthNeeded());
        }
        form->row(T("Result"), choice(*form, { T("Points (one total)"), T("Grade (grade scale)") }, G->mode == Grading::Mode::Points ? 0 : 1,
                                    [this, G, ch](int i) { G->mode = i == 0 ? Grading::Mode::Points : Grading::Mode::Grade; ch(); laterRebuild(); }), 220);
        if (G->mode == Grading::Mode::Points) {
            form->row(T("Points (maximum)"), numberField(*form, G->pointsMax, [G, ch](double v) { G->pointsMax = std::max(0.5, v); ch(); }), 110, T("e.g. 5"));
            form->row(T("Passed from (points)"), numberField(*form, G->passPoints, [G, ch](double v) { G->passPoints = std::max(0.0, v); ch(); }), 110, T("e.g. 3 of 5 = more than half"));
            form->row(T("Round the suggestion to"), numberField(*form, G->pointsRounding, [G, ch](double v) { G->pointsRounding = std::max(0.0, v); ch(); }), 110, T("e.g. 0.5"));
        } else {
            form->row(T("Grade in Moodle as"), choice(*form, { T("Grade name, German (Moodle scale)"), T("Grade name, English (Moodle scale)"), T("Grade number 1-5"), T("Percent") }, G->moodleGradeAs,
                                                   [G, ch](int i) { G->moodleGradeAs = i; ch(); }), 300);
            form->row(T("Pass from (%)"), numberField(*form, G->passPercent, [G, ch](double v) { G->passPercent = juce::jlimit(0.0, 100.0, v); ch(); }), 110, T("grades: only the limit 4 / 5 moves"));
        }
        form->row(T("Needs correction"), toggle(*form, T("= not passed"), G->blockingFailFails, [G, ch](bool b) { G->blockingFailFails = b; ch(); }), 140);
        form->row(T("Suggestion: minus per WARN"), numberField(*form, G->warnDeduct, [G, ch](double v) { G->warnDeduct = std::max(0.0, v); ch(); }), 110, T("points in the criterion of the check"));
        form->row(T("Suggestion: minus per FAIL"), numberField(*form, G->failDeduct, [G, ch](double v) { G->failDeduct = std::max(0.0, v); ch(); }), 110);
        form->row(T("Late: minus per day (%)"), numberField(*form, G->latePercentPerDay, [G, ch](double v) { G->latePercentPerDay = std::max(0.0, v); ch(); }), 110);
        form->row(T("Late: at most (%)"), numberField(*form, G->lateMaxPercent, [G, ch](double v) { G->lateMaxPercent = std::max(0.0, v); ch(); }), 110);
        form->section(T("Criteria (points)"));
        // short help: what the points and the automatic check mean
        form->help({ T("Each criterion has a maximum of points. Together they make 100 %."),
                     T("Automatic check on: MARK takes points off this criterion for every WARN or FAIL of an evaluated parameter."),
                     T("How much is set above (minus per WARN / FAIL). Parameters that are not active never take points off."),
                     T("Automatic check off: the criterion keeps its full points until you change them (e.g. creativity, sound design)."),
                     T("The suggestion is scaled to the total and rounded. Points you enter yourself always win.") });
        for (size_t i = 0; i < G->criteria.size(); ++i) {
            auto* row = form->own(new juce::Component());
            auto* name = new juce::TextEditor(); name->setFont(uiFont(12.5f)); name->setIndents(8, 6); name->setText(T(u(G->criteria[i].name)), false);
            auto* pts = new juce::TextEditor(); pts->setFont(monoFont(12.5f)); pts->setIndents(8, 6); pts->setJustification(juce::Justification::centredRight);
            pts->setText(juce::String(formatNumber(G->criteria[i].maxPoints, 2)), false); pts->setInputRestrictions(6, "0123456789.,");
            auto* checks = new juce::TextButton(T("Automatic check")); checks->setClickingTogglesState(true); checks->setToggleState(!G->criteria[i].checks.empty(), juce::dontSendNotification);
            checks->getProperties().set("hint", T("On: WARN and FAIL of the evaluated parameters (loudness, true peak, clipping ...) take points off this criterion"));
            auto* rm = new juce::TextButton(T("Remove"));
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
                if (checks->getToggleState()) G->criteria[i].checks = { "rate", "bits", "channels", "length", "lufs", "tp", "clip", "gaps", "stereo", "stfmt", "phase", "sync", "syncpop", "session", "layout", "lfe", "center", "surrounds", "front", "downmix", "data", "me" };
                else G->criteria[i].checks.clear();
                ch(); };
            rm->onClick = [this, G, i] { G->criteria.erase(G->criteria.begin() + (long)i); juce::MessageManager::callAsync([sp = juce::Component::SafePointer<PresetsPage>(this)] { if (sp) sp->changed(true); }); };
            form->row(TF("Criterion {1}", (int)i + 1), row, 460);
            layouts.add(lay);
            rowChildren.add(name); rowChildren.add(pts); rowChildren.add(checks); rowChildren.add(rm);
        }
        auto* addC = form->own(new juce::TextButton(T("Add a criterion")));
        addC->onClick = [this, G] { G->criteria.push_back({ newCriterionId(), s8(T("New criterion")), 10.0, {} }); juce::MessageManager::callAsync([sp = juce::Component::SafePointer<PresetsPage>(this)] { if (sp) sp->changed(true); }); };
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
        if (single) { vp.setBounds(r); if (form) form->setSize(vp.getWidth() - 10, std::max(vp.getHeight(), form->heightFor())); return; }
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
        if (single) return;
        auto r = getLocalBounds().reduced(12);
        g.setColour(pal().ln);
        g.drawRect(r.removeFromLeft(230).withTrimmedBottom(40).expanded(1), 1);
    }
};

struct SettingsContent : juce::Component {
    SettingsHost host;
    juce::TextButton tabs[6];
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
        static const char* names[] = { N("General"), N("Audio"), N("Grade scale"), N("Presets"), N("Sheets"), N("Texts") };
        for (int i = 0; i < 6; ++i) {
            tabs[i].setButtonText(T(names[i]));
            tabs[i].setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 5 ? juce::Button::ConnectedOnRight : 0));
            tabs[i].onClick = [this, i] { show(i); };
            addAndMakeVisible(tabs[i]);
        }
        setSize(1180, 760);
    }
    bool studio() const { return host.getStudio && host.getStudio(); }
    void show(int i) {
        if (i == 2 && studio()) i = 0;   // no grade scale in Studio QC
        if (i == current) return;
        current = i;
        for (int k = 0; k < 6; ++k) tabs[k].setToggleState(k == i, juce::dontSendNotification);
        page.reset();
        if (i == 0) page = std::make_unique<GeneralPage>(host);
        else if (i == 1) page = std::make_unique<AudioPage>(host);
        else if (i == 2) page = std::make_unique<ScalePage>(host);
        else if (i == 3) page = std::make_unique<PresetsPage>(host);
        else if (i == 4) page = makeSheetsPage(host);
        else page = std::make_unique<TextsPage>(host);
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
        auto top = getLocalBounds().removeFromTop(56).withSizeKeepingCentre((st ? 5 : 6) * 120, 32);
        for (int k = 0; k < 6; ++k) if (tabs[k].isVisible()) tabs[k].setBounds(top.removeFromLeft(120));
        if (page) page->setBounds(getLocalBounds().withTrimmedTop(57));
    }
};

} // namespace

SettingsWindow::SettingsWindow(SettingsHost host, int pg) : juce::DocumentWindow(T("MARK Settings"), pal().pn, closeButton) {
    setUsingNativeTitleBar(true);
    auto* c = new SettingsContent(std::move(host));
    setContentOwned(c, true);
    setResizable(true, false);
    setResizeLimits(1000, 600, 2400, 1800);   // Sheets: controls and preview side by side
    centreWithSize(1180, 760);
    c->show(pg);
}

// the criteria of one preset in a window of its own (the Start page opens it for the quick selection)
// Every change counts at once (saved, and the Start page shows it); "Done" only closes the window.
struct CriteriaContent : juce::Component {
    SettingsHost host;
    PresetsPage page;
    juce::Label note;
    juce::TextButton done { T("Done") };
    CriteriaContent(SettingsHost h, int index) : host(std::move(h)), page(host, index) {
        addAndMakeVisible(page);
        note.setText(T("Every change counts at once and is saved; the Start page shows it too."), juce::dontSendNotification);
        note.setFont(uiFont(12.0f));
        note.setColour(juce::Label::textColourId, pal().mu);
        addAndMakeVisible(note);
        done.getProperties().set("hint", T("Close the window (everything is already saved)"));
        done.onClick = [this] { if (auto* w = findParentComponentOfClass<juce::DocumentWindow>()) w->setVisible(false); };
        addAndMakeVisible(done);
    }
    void resized() override {
        auto r = getLocalBounds();
        auto bar = r.removeFromBottom(52).reduced(20, 10);
        done.setBounds(bar.removeFromRight(120));
        bar.removeFromRight(12);
        note.setBounds(bar);
        page.setBounds(r);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(pal().pn);
        g.setColour(pal().ln);
        g.fillRect(0, getHeight() - 52, getWidth(), 1);   // a line above the bar
    }
    void lookAndFeelChanged() override { note.setColour(juce::Label::textColourId, pal().mu); }
};

CriteriaWindow::CriteriaWindow(SettingsHost host, int presetIndex) : juce::DocumentWindow(T("Assessment criteria"), pal().pn, closeButton) {
    setUsingNativeTitleBar(true);
    setContentOwned(new CriteriaContent(std::move(host), presetIndex), true);
    setResizable(true, false);
    setResizeLimits(760, 520, 1600, 1800);
    centreWithSize(900, 780);
}
void CriteriaWindow::reload() { if (auto* c = dynamic_cast<CriteriaContent*>(getContentComponent())) c->page.reload(); }

void SettingsWindow::rebuild() {
    setName(T("MARK Settings"));
    if (auto* c = dynamic_cast<SettingsContent*>(getContentComponent())) {
        static const char* names[] = { N("General"), N("Audio"), N("Grade scale"), N("Presets"), N("Sheets"), N("Texts") };
        for (int i = 0; i < 6; ++i) c->tabs[i].setButtonText(T(names[i]));
        const int keep = c->current; c->current = -1; c->show(keep);
    }
}

void SettingsWindow::showPage(int pg) {
    if (auto* c = dynamic_cast<SettingsContent*>(getContentComponent())) c->show(pg);
    setVisible(true);
    toFront(true);
}

} // namespace mark
