#include "SheetEditor.h"
#include "Lang.h"
#include "Pdf.h"
#include "Theme.h"
#include <algorithm>

namespace mark {

// ---- the example submission (the preview's content when no file is loaded) ----

Item sampleItemForSheets(bool studio) {
    Item it;
    it.state = Item::State::Ready;
    it.tcStart = studio ? 36000.0 : 0.0;
    it.format = "WAV · PCM 48 kHz 24 bit"_u;   // i18n: no
    it.report.durationSec = studio ? 1312.0 : 94.0;
    it.report.sampleRate = 48000.0; it.report.bitsPerSample = 24; it.report.channels = studio ? 6 : 2;
    it.report.integratedLufs = studio ? -23.1 : -20.4; it.report.truePeakDbtp = studio ? -1.4 : -0.3; it.report.loudnessRangeLu = studio ? 11.2 : 6.8;
    auto chk = [&](const char* id, const char* label, const char* value, Status st, const char* hint) { it.checks.push_back({ id, tr(label), tr(value), tr(hint), st }); };
    auto mk = [&](double t, const char* text, Status st, bool aut) { Marker m; m.id = (int)it.markers.size() + 1; m.time = t; m.text = tr(text); m.status = st; m.automatic = aut; it.markers.push_back(m); };
    if (studio) {
        it.file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("SE_S09_E04_MainMix_51_R128.wav");
        chk("sr", N("Sample rate"), N("48.0 kHz"), Status::Pass, N(""));
        chk("channels", N("Channels"), N("5.1"), Status::Pass, N(""));
        chk("integrated", N("Integrated"), N("-23.1 LUFS"), Status::Pass, N(""));
        chk("tp", N("True peak"), N("-1.4 dBTP"), Status::Warn, N("Limit -1.0 dBTP, keep some headroom."));
        chk("lra", N("Loudness range"), N("11.2 LU"), Status::Info, N(""));
        chk("surrounds", N("Surrounds"), N("used"), Status::Pass, N(""));
        mk(212.4, N("Dialog pop on the cut, fix in the DX stem"), Status::Fail, false);
        mk(587.0, N("Ambience gap after the scene change"), Status::Warn, false);
        mk(1003.5, N("Loudest moment -12.4 LUFS short-term"), Status::Info, true);
        it.comment = tr("Overall clean. Please fix the pop at 10:03:32 and send a new master.");
        it.verdict = Verdict::NeedsCorrection;
    } else {
        it.file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Huber_Lena_Exercise3_Mix.wav");
        it.moodle.ok = true; it.moodle.fullName = "Lena Huber"; it.firstName = "Lena"; it.lastName = "Huber";   // i18n: no
        chk("sr", N("Sample rate"), N("48.0 kHz"), Status::Pass, N(""));
        chk("integrated", N("Integrated"), N("-20.4 LUFS"), Status::Warn, N("Target -23 LUFS, +/- 1 LU"));
        chk("tp", N("True peak"), N("-0.3 dBTP"), Status::Fail, N("Limit -1.0 dBTP"));
        chk("phase", N("Correlation"), N("+0.62"), Status::Pass, N(""));
        mk(12.3, "", Status::Fail, true); it.markers.back().check = "tp"; it.markers.back().value = -0.3; it.markers.back().text = tr("True peak -0.3 dBTP");
        mk(41.0, N("Nice transition into the rain, the room tone carries it"), Status::Info, false);
        mk(66.5, N("Footsteps a bit early against the picture"), Status::Warn, false);
        it.comment = tr("Great atmosphere and a clear mix. Bring the overall level down a little and keep the peaks under -1 dBTP.");
        it.verdict = Verdict::ApprovedWithNotes;
        it.result.grade = 2; it.result.gradeLabelDe = "Gut"; it.result.gradeLabelEn = "Good";   // i18n: no
        it.result.percent = 82.0; it.result.passed = true; it.result.exercisePoints = 4.1;   // 82 % of the default 5 points
        it.result.points = { 8.0, 5.5, 3.0 }; it.result.total = 16.5; it.result.totalMax = 20.0;
    }
    return it;
}

namespace {

// ---- small parts ----

// a colour swatch: click opens a colour picker (with a hex field)
struct Swatch : juce::Component, juce::ChangeListener {
    juce::String* value = nullptr;
    std::function<void()> changed;
    juce::String label;
    Swatch(const juce::String& l) : label(l) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    juce::String emptyText;   // a value that may be empty ("Standard"): shown with this word and a hollow swatch
    juce::Colour col() const { return value && value->isNotEmpty() ? juce::Colour::fromString("ff" + value->trimCharactersAtStart("#")) : juce::Colours::black; }
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        auto r = getLocalBounds().toFloat().reduced(1.0f);
        auto sw = r.removeFromLeft(r.getHeight()).reduced(3.0f);
        if (value && value->isEmpty()) {
            g.setColour(p.mu); g.drawRoundedRectangle(sw.reduced(0.5f), 5.0f, 1.0f);
            g.drawLine(sw.getX() + 4, sw.getBottom() - 4, sw.getRight() - 4, sw.getY() + 4, 1.0f);
            g.setColour(p.ink); g.setFont(uiFont(12.0f));
            g.drawText(label, r.withTrimmedLeft(8.0f).removeFromTop(r.getHeight() * 0.55f), juce::Justification::bottomLeft, true);
            g.setColour(p.mu); g.setFont(uiFont(11.0f));
            g.drawText(emptyText, r.withTrimmedLeft(8.0f).withTrimmedTop(r.getHeight() * 0.55f), juce::Justification::topLeft, true);
            return;
        }
        g.setColour(col()); g.fillRoundedRectangle(sw, 5.0f);
        g.setColour(p.ln); g.drawRoundedRectangle(sw, 5.0f, 1.0f);
        g.setColour(p.ink); g.setFont(uiFont(12.0f));
        g.drawText(label, r.withTrimmedLeft(8.0f).removeFromTop(r.getHeight() * 0.55f), juce::Justification::bottomLeft, true);
        g.setColour(p.mu); g.setFont(monoFont(11.0f, false));
        g.drawText(value ? *value : juce::String(), r.withTrimmedLeft(8.0f).withTrimmedTop(r.getHeight() * 0.55f), juce::Justification::topLeft, true);
    }
    void mouseUp(const juce::MouseEvent&) override {
        auto sel = std::make_unique<juce::ColourSelector>(juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour
                                                          | juce::ColourSelector::showSliders | juce::ColourSelector::showColourspace);
        sel->setCurrentColour(col(), juce::dontSendNotification);
        sel->setSize(300, 360);
        sel->addChangeListener(this);
        juce::CallOutBox::launchAsynchronously(std::move(sel), getScreenBounds(), nullptr);
    }
    void changeListenerCallback(juce::ChangeBroadcaster* b) override {
        if (auto* s = dynamic_cast<juce::ColourSelector*>(b); s && value) {
            *value = "#" + s->getCurrentColour().toDisplayString(false).toLowerCase();
            repaint();
            if (changed) changed();
        }
    }
};

// the blocks: tick (on/off), name, its width; drag a row to move it, click it to edit it below the list
struct BlockList : juce::Component {
    SheetLayout* layout = nullptr;
    std::function<void()> changed;
    std::function<void(int)> onSelect;
    int selected = -1, hover = -1, dragFrom = -1, dragTo = -1;
    bool moved = false;
    static constexpr int rowH = 34;
    int heightFor() const { return layout ? (int)layout->blocks.size() * rowH : 0; }
    juce::Rectangle<int> tick(int i) const { return { 30, i * rowH + 7, 20, 20 }; }
    static juce::String widthName(BlockWidth w) {
        switch (w) { case BlockWidth::TwoThirds: return "2/3"; case BlockWidth::Half: return "1/2"; case BlockWidth::Third: return "1/3"; case BlockWidth::Full: break; }   // i18n: no
        return T("Full width");
    }
    static bool ownLook(const SheetBlock& b) { return b.title.isNotEmpty() || b.text.isNotEmpty() || b.fontSize > 0 || b.colText.isNotEmpty() || b.colFill.isNotEmpty(); }
    void paint(juce::Graphics& g) override {
        if (!layout) return;
        const auto& p = pal();
        for (int i = 0; i < (int)layout->blocks.size(); ++i) {
            const auto& b = layout->blocks[(size_t)i];
            auto row = juce::Rectangle<int>(0, i * rowH, getWidth(), rowH);
            if (i == selected) { g.setColour(p.sel.withAlpha(0.55f)); g.fillRect(row); }
            else if (i == dragFrom || i == hover) { g.setColour(p.sel.withAlpha(0.22f)); g.fillRect(row); }
            g.setColour(p.ln); g.fillRect(row.removeFromBottom(1));
            // grip
            g.setColour(p.mu);
            for (int k = 0; k < 3; ++k) for (int c = 0; c < 2; ++c) g.fillEllipse(10.0f + c * 5.0f, (float)(i * rowH + 11 + k * 5), 2.6f, 2.6f);
            // tick
            const auto t = tick(i).toFloat();
            if (b.on) { g.setColour(p.accent); g.fillRoundedRectangle(t, 4.0f); g.setColour(p.accentInk);
                        juce::Path ck; ck.startNewSubPath(t.getX() + 5, t.getCentreY()); ck.lineTo(t.getX() + 9, t.getBottom() - 5); ck.lineTo(t.getRight() - 4, t.getY() + 5);
                        g.strokePath(ck, juce::PathStrokeType(2.0f)); }
            else { g.setColour(p.mu); g.drawRoundedRectangle(t.reduced(0.5f), 4.0f, 1.0f); }
            // width on the right, then (if changed) a note that the block has its own text or look
            const juce::String wn = widthName(b.width);
            g.setFont(uiFont(11.0f)); g.setColour(p.mu);
            const int ww = juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f), wn) + 12;
            g.drawText(wn, getWidth() - ww - 4, i * rowH, ww, rowH, juce::Justification::centredRight, false);
            int right = getWidth() - ww - 10;
            if (ownLook(b)) {
                const juce::String on = T("edited");
                const int ow = juce::GlyphArrangement::getStringWidthInt(uiFont(10.5f, true), on) + 16;
                drawChip(g, juce::Rectangle<float>((float)(right - ow), (float)(i * rowH + 8), (float)ow, 18.0f), on, p.accent);
                right -= ow + 8;
            }
            // name and hint
            const auto info = std::find_if(sheetBlocks(layout->kind).begin(), sheetBlocks(layout->kind).end(), [&](auto& x) { return b.id == x.id; });
            g.setColour(b.on ? p.ink : p.mu); g.setFont(uiFont(12.5f, true));
            const int nx = 60, nw = juce::jmin(std::max(120, right - nx - 40), juce::GlyphArrangement::getStringWidthInt(uiFont(12.5f, true), T(sheetBlockName(layout->kind, b.id))) + 16);
            g.drawText(T(sheetBlockName(layout->kind, b.id)), nx, i * rowH, nw, rowH, juce::Justification::centredLeft, true);
            if (info != sheetBlocks(layout->kind).end() && right - nx - nw > 40) {
                g.setColour(p.mu); g.setFont(uiFont(11.0f));
                g.drawText(T(info->hint), nx + nw, i * rowH, right - nx - nw, rowH, juce::Justification::centredLeft, true);
            }
        }
        if (dragFrom >= 0 && dragTo >= 0 && dragTo != dragFrom && dragTo != dragFrom + 1) {
            g.setColour(p.mint); g.fillRect(0, dragTo * rowH - 1, getWidth(), 3);
        }
    }
    int rowAt(int y) const { return juce::jlimit(0, (int)layout->blocks.size() - 1, y / rowH); }
    void mouseMove(const juce::MouseEvent& e) override {
        if (!layout || layout->blocks.empty()) return;
        const int i = rowAt(e.y);
        if (i != hover) { hover = i; repaint(); }
        setMouseCursor(tick(i).expanded(6).contains(e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        getProperties().set("hint", "Blocks · tick: show or hide. Drag: change the order. Click: edit its title, text, width, size and colours below"_u);
    }
    void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (!layout || layout->blocks.empty()) return;
        const int i = rowAt(e.y);
        if (tick(i).expanded(6).contains(e.getPosition())) { layout->blocks[(size_t)i].on = !layout->blocks[(size_t)i].on; repaint(); if (changed) changed(); return; }
        dragFrom = i; dragTo = i; moved = false;
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (dragFrom < 0 || e.getDistanceFromDragStart() < 4) return;
        moved = true;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        dragTo = juce::jlimit(0, (int)layout->blocks.size(), (e.y + rowH / 2) / rowH);
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        if (dragFrom >= 0 && !moved) {   // a click: this block in the editor below
            selected = dragFrom;
            if (onSelect) onSelect(selected);
        } else if (dragFrom >= 0 && dragTo >= 0 && dragTo != dragFrom && dragTo != dragFrom + 1) {
            const juce::String selId = selected >= 0 ? layout->blocks[(size_t)selected].id : juce::String();
            auto b = layout->blocks[(size_t)dragFrom];
            layout->blocks.erase(layout->blocks.begin() + dragFrom);
            const int to = dragTo > dragFrom ? dragTo - 1 : dragTo;
            layout->blocks.insert(layout->blocks.begin() + to, b);
            for (int k = 0; k < (int)layout->blocks.size(); ++k) if (layout->blocks[(size_t)k].id == selId) selected = k;   // the selection moves along
            if (changed) changed();
        }
        dragFrom = dragTo = -1;
        repaint();
    }
};

// the preview: the pages of the PDF, one under the other, scaled to the width
struct Pages : juce::Component {
    std::vector<juce::Image> pages;
    juce::String message;
    int heightFor(int w) const {
        int h = 16;
        for (auto& p : pages) h += (int)std::round((w - 32) * (double)p.getHeight() / std::max(1, p.getWidth())) + 16;
        return std::max(h, 200);
    }
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        g.fillAll(p.bg);
        if (pages.empty()) {
            g.setColour(p.mu); g.setFont(uiFont(12.5f));
            g.drawFittedText(message, getLocalBounds().reduced(24), juce::Justification::centred, 4);
            return;
        }
        int y = 16;
        const int w = getWidth() - 32;
        for (auto& img : pages) {
            const int h = (int)std::round(w * (double)img.getHeight() / std::max(1, img.getWidth()));
            g.setColour(juce::Colours::black.withAlpha(0.18f)); g.fillRect(18, y + 3, w, h);
            g.setOpacity(1.0f);   // drawImage uses the current colour's alpha
            g.drawImage(img, 16, y, w, h, 0, 0, img.getWidth(), img.getHeight());
            y += h + 16;
        }
    }
};

// test hook: the snapshot renders the preview with a browser (Linux has no PDF writer)
std::function<bool(const juce::String&, const SheetLayout&, std::vector<juce::Image>&)>& previewRenderer() {
    static std::function<bool(const juce::String&, const SheetLayout&, std::vector<juce::Image>&)> f;
    return f;
}

// ---- the page ----

struct SheetsPage : juce::Component, private juce::Timer {
    SettingsHost& host;
    SheetTemplates t;
    SheetKind kind = SheetKind::Feedback;
    SheetLayout* cur = nullptr;

    juce::TextButton kindFb { T("Feedback sheet") }, kindRep { T("QC report") };
    juce::ComboBox templ;
    juce::TextButton saveAs { T("Save as ...") }, renameBtn { T("Rename ...") }, deleteBtn { T("Delete") }, resetBtn { T("Reset") };
    juce::Viewport leftView, rightView;
    struct Left : juce::Component {   // the controls; the owner paints the section titles and labels
        std::function<void(juce::Graphics&)> paintFn;
        void paint(juce::Graphics& g) override { if (paintFn) paintFn(g); }
    } left;
    Pages pages;
    BlockList blocks;
    juce::OwnedArray<juce::Component> controls;
    struct Row { juce::String label; juce::Component* c = nullptr; int w = 0; bool section = false; int h = 34; };
    std::vector<Row> rows;
    juce::StringArray fonts;
    bool building = false;

    explicit SheetsPage(SettingsHost& h) : host(h) {
        t = loadSheetTemplates();
        kind = host.getStudio && host.getStudio() ? SheetKind::Report : SheetKind::Feedback;
        fonts.add("Titillium Web"); fonts.add("Ubuntu"); fonts.add("Mulish"); fonts.add("Red Hat Mono");   // i18n: no
        for (auto& f : juce::Font::findAllTypefaceNames()) if (!fonts.contains(f)) fonts.add(f);

        for (auto* b : { &kindFb, &kindRep }) { b->setClickingTogglesState(false); addAndMakeVisible(*b); }
        kindFb.setConnectedEdges(juce::Button::ConnectedOnRight); kindRep.setConnectedEdges(juce::Button::ConnectedOnLeft);
        kindFb.onClick = [this] { setKind(SheetKind::Feedback); };
        kindRep.onClick = [this] { setKind(SheetKind::Report); };
        kindFb.getProperties().set("hint", "The sheet the students get (Teaching)");
        kindRep.getProperties().set("hint", "The QC report of a master (Studio QC, Finish: Report)");
        addAndMakeVisible(templ);
        templ.getProperties().set("hint", "The template in use for this sheet: the exports use it");
        templ.onChange = [this] { if (!building) { const int i = templ.getSelectedItemIndex(); if (i >= 0) pickTemplate(t.names(kind)[i]); } };
        for (auto* b : { &saveAs, &renameBtn, &deleteBtn, &resetBtn }) addAndMakeVisible(*b);
        saveAs.getProperties().set("hint", "Save the layout as a new template");
        resetBtn.getProperties().set("hint", "Back to MARK's standard layout (the name stays)");
        saveAs.onClick = [this] { askName(T("Save the layout as"), cur ? T(cur->name) + " 2" : T("My layout"), [this](const juce::String& n) {
            SheetLayout copy = *cur; copy.name = n; t.layouts.push_back(copy); pickTemplate(n); }); };
        renameBtn.onClick = [this] { askName(T("Rename the template"), cur ? T(cur->name) : juce::String(), [this](const juce::String& n) {
            (kind == SheetKind::Feedback ? t.activeFeedback : t.activeReport) = n; cur->name = n; save(); refreshTemplates(); }); };
        deleteBtn.onClick = [this] {
            if (t.names(kind).size() <= 1 || !cur) return;
            const juce::String gone = cur->name;
            t.layouts.erase(std::remove_if(t.layouts.begin(), t.layouts.end(), [&](const SheetLayout& l) { return l.kind == kind && l.name == gone; }), t.layouts.end());
            pickTemplate(t.names(kind)[0]);
        };
        resetBtn.onClick = [this] { if (!cur) return; const juce::String n = cur->name; *cur = defaultSheetLayout(kind); cur->name = n; save(); build(); };

        left.paintFn = [this](juce::Graphics& g) { paintLeft(g); };
        leftView.setViewedComponent(&left, false);
        leftView.setScrollBarsShown(true, false);
        addAndMakeVisible(leftView);
        rightView.setViewedComponent(&pages, false);
        rightView.setScrollBarsShown(true, false);
        addAndMakeVisible(rightView);
        blocks.changed = [this] { edited(); };
        blocks.onSelect = [this](int i) { selBlock = i; laterBuild(); };
        setKind(kind);
    }
    ~SheetsPage() override { stopTimer(); }

    void setKind(SheetKind k) {
        kind = k;
        kindFb.setToggleState(k == SheetKind::Feedback, juce::dontSendNotification);
        kindRep.setToggleState(k == SheetKind::Report, juce::dontSendNotification);
        pickTemplate(k == SheetKind::Feedback ? t.activeFeedback : t.activeReport);
    }
    void pickTemplate(const juce::String& name) {
        selBlock = -1;
        cur = t.find(kind, name);
        if (!cur) cur = t.find(kind, t.names(kind)[0]);
        if (sheetEditorStartBlockForTests() >= 0) selBlock = sheetEditorStartBlockForTests();
        (kind == SheetKind::Feedback ? t.activeFeedback : t.activeReport) = cur->name;
        save();
        refreshTemplates();
        build();
    }
    void refreshTemplates() {
        building = true;
        templ.clear(juce::dontSendNotification);
        for (auto& n : t.names(kind)) templ.addItem(T(n), templ.getNumItems() + 1);   // "Standard" in MARK's language
        templ.setText(cur ? T(cur->name) : juce::String(), juce::dontSendNotification);
        deleteBtn.setEnabled(t.names(kind).size() > 1);
        building = false;
    }
    void askName(const juce::String& title, const juce::String& start, std::function<void(const juce::String&)> done) {
        auto* w = new juce::AlertWindow(title, T("Name of the template"), juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor("name", start);
        w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
        w->addButton(T("Cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SheetsPage> self(this);
        w->enterModalState(true, juce::ModalCallbackFunction::create([self, w, done](int r) {
            if (self == nullptr || r != 1) return;
            juce::String n = w->getTextEditorContents("name").trim();
            if (n.isEmpty()) return;
            while (self->t.find(self->kind, n) != nullptr) n += " 2";   // names are unique per sheet
            done(n);
        }), true);
    }
    void save() { saveSheetTemplates(t); }
    // built again a moment later (a control may still be in its callback), at the same scroll position
    void laterBuild() {
        juce::Component::SafePointer<SheetsPage> sp(this);
        juce::MessageManager::callAsync([sp] {
            if (!sp) return;
            const auto pos = sp->leftView.getViewPosition();
            sp->build();
            sp->leftView.setViewPosition(pos);
        });
    }
    int selBlock = -1;   // the block in the editor under the list
    void edited() { save(); startTimer(350); }   // the preview follows a moment later

    // ---- the controls ----
    template <class C> C* own(C* c) { controls.add(c); left.addAndMakeVisible(c); return c; }
    void section(const juce::String& s) { rows.push_back({ s, nullptr, 0, true, 40 }); }
    void row(const juce::String& label, juce::Component* c, int w, int h = 34) { rows.push_back({ label, c, w, false, h }); }
    juce::ComboBox* combo(const juce::StringArray& items, int sel, std::function<void(int)> on) {
        auto* c = own(new juce::ComboBox());
        c->addItemList(items, 1);
        c->setSelectedItemIndex(sel, juce::dontSendNotification);
        c->onChange = [this, c, on] { on(c->getSelectedItemIndex()); edited(); };
        return c;
    }
    juce::ComboBox* fontCombo(juce::String& v) {
        auto* c = own(new juce::ComboBox());
        c->addItemList(fonts, 1);
        c->setText(v, juce::dontSendNotification);
        c->setEditableText(false);
        c->onChange = [this, c, &v] { v = c->getText(); edited(); };
        return c;
    }
    juce::TextEditor* number(double& v, double lo, double hi) {
        auto* e = own(new juce::TextEditor());
        e->setFont(monoFont(12.5f, false)); e->setIndents(8, 6);
        e->setJustification(juce::Justification::centredRight);
        e->setInputRestrictions(5, "0123456789.,");
        e->setText(juce::String(v, 1).trimCharactersAtEnd("0").trimCharactersAtEnd("."), false);
        e->onTextChange = [this, e, &v, lo, hi] { const double x = e->getText().replaceCharacter(',', '.').getDoubleValue(); if (x >= lo && x <= hi) { v = x; edited(); } };
        return e;
    }
    juce::TextEditor* text(juce::String& v, bool multi) {
        auto* e = own(new juce::TextEditor());
        e->setFont(uiFont(12.5f)); e->setIndents(8, 6);
        e->setMultiLine(multi, true); e->setReturnKeyStartsNewLine(multi);
        e->setText(v, false);
        e->onTextChange = [this, e, &v] { v = e->getText(); edited(); };
        return e;
    }
    juce::TextButton* onOff(const juce::String& label, bool& v) {
        auto* b = own(new juce::TextButton(label));
        b->setClickingTogglesState(true);
        b->setToggleState(v, juce::dontSendNotification);
        b->onClick = [this, b, &v] { v = b->getToggleState(); edited(); };
        return b;
    }
    Swatch* swatch(const juce::String& label, juce::String& v) {
        auto* s = own(new Swatch(label));
        s->value = &v; s->changed = [this] { edited(); };
        return s;
    }

    void build() {
        controls.clear();
        rows.clear();
        if (!cur) return;
        SheetLayout& l = *cur;
        blocks.layout = &l;
        left.addAndMakeVisible(blocks);

        section(T("Blocks · tick: show, drag: order, click: edit"));
        blocks.selected = selBlock;
        rows.push_back({ {}, &blocks, -1, false, blocks.heightFor() });

        // the selected block: its own heading, text, width, size and colours (empty = the standard, shown grey)
        if (selBlock >= 0 && selBlock < (int)l.blocks.size()) {
            SheetBlock& b = l.blocks[(size_t)selBlock];
            const bool de = german();
            section(TF("Block: {1}", T(sheetBlockName(kind, b.id))));
            if (b.id == "header") {
                row(T("Header text"), text(l.headerText, true), 300, 60);
            } else if (b.id == "footer") {
                row(T("Footer text"), text(l.footerText, true), 300, 60);
            } else {
                if (const auto dt = sheetDefaultTitle(kind, b.id, de); dt.isNotEmpty() || b.title.isNotEmpty()) {
                    auto* e = text(b.title, false);
                    e->setTextToShowWhenEmpty(dt, pal().mu);
                    e->getProperties().set("hint", "The block's heading · empty = the standard (grey)"_u);
                    row(T("Title"), e, 300);
                }
                auto* e = text(b.text, true);
                e->setTextToShowWhenEmpty(sheetTextReplacesBody(b.id) ? sheetDefaultText(kind, b.id, de) : T("Your own text under the title (optional)"), pal().mu);
                e->getProperties().set("hint", "Your own text in this block · placeholders like {first} {file} {course} work here"_u);
                row(T("Text"), e, 300, 72);
            }
            row(T("Width"), combo({ T("Full width"), "2/3", "1/2", "1/3" }, (int)b.width, [&b](int i) { b.width = (BlockWidth)i; }), 140);   // i18n: no
            {
                auto* sz = number(b.fontSize, 0, 48);
                sz->setTextToShowWhenEmpty(T("Standard"), pal().mu);
                if (b.fontSize <= 0) sz->setText({}, false);
                sz->getProperties().set("hint", "Text size of this block in pt · empty = the standard size"_u);
                row(T("Text size (pt)"), sz, 100);
            }
            for (auto [name, v] : { std::pair<const char*, juce::String*> { N("Text colour"), &b.colText }, { N("Field colour"), &b.colFill } }) {
                auto* box = own(new juce::Component());
                auto* sw = swatch(T(name), *v);
                sw->emptyText = T("Standard");
                auto* clear = new juce::TextButton(T("Standard"));
                controls.add(clear);
                clear->getProperties().set("hint", "Back to the sheet's colours");
                clear->setEnabled(v->isNotEmpty());
                clear->onClick = [this, v] { v->clear(); edited(); laterBuild(); };
                sw->changed = [this] { edited(); laterBuild(); };
                left.removeChildComponent(sw);
                box->addAndMakeVisible(sw); box->addAndMakeVisible(clear);
                row(T(name), box, 300, 44);
            }
            {
                auto* reset = own(new juce::TextButton(T("Reset this block")));
                reset->getProperties().set("hint", "The block's standard title, text, width, size and colours");
                reset->onClick = [this, &b] { const auto id = b.id; const bool on = b.on; b = SheetBlock(); b.id = id; b.on = on; edited(); laterBuild(); };
                row({}, reset, juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), reset->getButtonText()) + 30);
            }
        } else {
            auto* note = own(new juce::Label({}, T("Click a block to change its title, text, width, size and colours.")));
            note->setFont(uiFont(11.5f)); note->setColour(juce::Label::textColourId, pal().mu);
            row({}, note, 400, 26);
        }

        // fonts with their sizes next to them
        section(T("Fonts and sizes (pt)"));
        auto fontAndSize = [this](const juce::String& label, juce::String& font, double& size, double lo, double hi, const char* hint) {
            auto* box = own(new juce::Component());
            auto* f = fontCombo(font);
            auto* n = number(size, lo, hi);
            n->getProperties().set("hint", hint);
            f->onChange = [this, f, &font] { font = f->getText(); edited(); laterBuild(); };   // Title and Heading share a font: both rows follow
            left.removeChildComponent(f); left.removeChildComponent(n);
            box->addAndMakeVisible(f); box->addAndMakeVisible(n);
            row(label, box, 300);
        };
        fontAndSize(T("Title"), l.fontHeading, l.sizeTitle, 8, 48, N("Size of the title in pt (standard 14)"));
        fontAndSize(T("Heading"), l.fontHeading, l.sizeHeading, 6, 36, N("Size of the headings in pt (standard 12)"));
        fontAndSize(T("Text"), l.fontBody, l.sizeBody, 6, 24, N("Size of the text in pt (standard 10)"));
        fontAndSize(T("Small"), l.fontBody, l.sizeSmall, 5, 20, N("Size of small text, notes and the footer in pt (standard 8)"));
        row(T("Timecode and values"), fontCombo(l.fontMono), 222);

        section(T("Colours"));
        {
            auto* box = own(new juce::Component());
            const std::pair<const char*, juce::String*> cs[] = { { N("Accent"), &l.colAccent }, { N("Text"), &l.colText }, { N("Muted"), &l.colMuted },
                                                                  { N("Lines"), &l.colLine }, { N("Rules"), &l.colRule }, { N("Background"), &l.colBackground }, { N("Pass"), &l.colPass },
                                                                  { N("Warn"), &l.colWarn }, { N("Fail"), &l.colFail }, { N("Info"), &l.colInfo } };
            for (auto& [n, v] : cs) { auto* s = swatch(T(n), *v); left.removeChildComponent(s); box->addAndMakeVisible(s); }
            rows.push_back({ {}, box, -1, false, 4 * 44 });
        }

        section(T("Status and shapes"));
        row(T("Status position"), combo({ T("Points row, middle"), T("Points row, right"), T("Own row, left"), T("Own row, centre"), T("Own row, right") }, l.statusPos, [&l](int i) { l.statusPos = i; }), 180);
        row(T("Status display"), combo({ T("Solid bar"), T("Outlined bar"), T("Small chip") }, l.statusStyle, [&l](int i) { l.statusStyle = i; }), 160);
        row(T("Icons"), combo({ T("None"), T("Lines"), T("Circle badge"), T("Square badge"), T("Traffic light"), T("Package") }, l.iconStyle, [&l](int i) { l.iconStyle = i; }), 160);
        row(T("Corner radius (px)"), number(l.cornerPx, 0, 16), 80);

        section(T("Logo, header and footer"));
        {
            auto* box = own(new juce::Component());
            auto* choose = new juce::TextButton(l.logoPath.isEmpty() ? T("Choose logo ...") : juce::File(l.logoPath).getFileName());
            auto* remove = new juce::TextButton(T("Remove"));
            controls.add(choose); controls.add(remove);
            box->addAndMakeVisible(choose); box->addAndMakeVisible(remove);
            choose->getProperties().set("hint", "PNG, JPG or SVG; it is built into every sheet");
            remove->setEnabled(l.logoPath.isNotEmpty());
            choose->onClick = [this] {
                chooser = std::make_unique<juce::FileChooser>(T("Logo for the sheet"), juce::File(cur->logoPath), "*.png;*.jpg;*.jpeg;*.svg");
                juce::Component::SafePointer<SheetsPage> self(this);
                chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self](const juce::FileChooser& fc) {
                    if (self == nullptr || fc.getResult() == juce::File()) return;
                    self->cur->logoPath = fc.getResult().getFullPathName();
                    // a logo wants the header: switch it on
                    for (auto& b : self->cur->blocks) if (b.id == "header") b.on = true;
                    self->save(); self->build();
                });
            };
            remove->onClick = [this] { cur->logoPath = {}; save(); build(); };
            row(T("Logo"), box, 300);
        }
        row(T("Logo position"), combo({ T("Left"), T("Centre"), T("Right") }, l.logoAlign, [&l](int i) { l.logoAlign = i; }), 140);
        row(T("Logo height (mm)"), number(l.logoHeightMm, 4, 60), 80);
        row(T("Header text"), text(l.headerText, true), 300, 60);
        row(T("Footer text"), text(l.footerText, true), 300, 60);
        {
            auto* note = own(new juce::Label({}, T("Placeholders: {first} {course} {teacher} {exercise} {file} {csv} {date} {time}")));
            note->setFont(uiFont(11.0f)); note->setColour(juce::Label::textColourId, pal().mu);
            row({}, note, 330, 24);
        }

        section(T("Page and files"));
        row(T("File names"), text(l.fileName, false), 300);
        {
            auto* note = own(new juce::Label({}, T("Names of the sheet, marker CSV and voice notes (without ending). Placeholders: {file} {student} {first} {last} {date}")));
            note->setFont(uiFont(11.0f)); note->setColour(juce::Label::textColourId, pal().mu);
            row({}, note, 330, 40);
        }
        row(T("Paper"), combo({ "A4", T("US Letter") }, l.paper, [&l](int i) { l.paper = i; }), 140);
        row(T("Margin (mm)"), number(l.marginMm, 5, 40), 80);
        {
            auto* box = own(new juce::Component());
            auto* h = onOff("HTML", l.writeHtml); auto* p = onOff("PDF", l.writePdf);
            left.removeChildComponent(h); left.removeChildComponent(p);
            box->addAndMakeVisible(h); box->addAndMakeVisible(p);
            h->setConnectedEdges(juce::Button::ConnectedOnRight); p->setConnectedEdges(juce::Button::ConnectedOnLeft);
            h->getProperties().set("hint", "A web page: opens everywhere (the reader needs the fonts)");
            p->getProperties().set("hint", "A PDF: looks the same everywhere (fonts built in)");
            row(T("Write"), box, 160);
        }
        recolourTextEditors(left);
        layoutLeft();
        updatePreview();
    }
    void layoutLeft() {
        const int w = leftView.getWidth() - leftView.getScrollBarThickness();
        const int labelW = 170;
        int y = 8;
        for (auto& r : rows) {
            if (r.section) { y += r.h; continue; }
            if (r.c) {
                if (r.w < 0) r.c->setBounds(16, y + 2, w - 32, r.h - 4);
                else r.c->setBounds(16 + labelW, y + 2, std::min(r.w, w - labelW - 32), r.h - 4);
                // the boxes lay out their children
                const auto b = r.c->getLocalBounds();
                if (r.c->getNumChildComponents() == 4 && dynamic_cast<juce::TextEditor*>(r.c->getChildComponent(0))) {
                    for (int k = 0; k < 4; ++k) r.c->getChildComponent(k)->setBounds(k * (b.getWidth() / 4), 0, b.getWidth() / 4 - 6, b.getHeight());
                } else if (r.c->getNumChildComponents() == 10) {
                    for (int k = 0; k < 10; ++k) r.c->getChildComponent(k)->setBounds((k % 3) * (b.getWidth() / 3), (k / 3) * 44, b.getWidth() / 3 - 6, 40);
                } else if (r.c->getNumChildComponents() == 2) {
                    auto bb = b;
                    if (auto* first = dynamic_cast<juce::TextButton*>(r.c->getChildComponent(0)); first && (first->isConnectedOnLeft() || first->isConnectedOnRight())) {
                        r.c->getChildComponent(0)->setBounds(bb.removeFromLeft(b.getWidth() / 2));
                        r.c->getChildComponent(1)->setBounds(bb);
                    } else if (dynamic_cast<juce::TextEditor*>(r.c->getChildComponent(1))) {   // font, then its size
                        r.c->getChildComponent(1)->setBounds(bb.removeFromRight(70));
                        bb.removeFromRight(8);
                        r.c->getChildComponent(0)->setBounds(bb);
                    } else if (dynamic_cast<Swatch*>(r.c->getChildComponent(0))) {   // colour, then "Standard"
                        const int bw = juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), static_cast<juce::TextButton*>(r.c->getChildComponent(1))->getButtonText()) + 28;
                        r.c->getChildComponent(1)->setBounds(bb.removeFromRight(bw).withSizeKeepingCentre(bw, 30));
                        bb.removeFromRight(8);
                        r.c->getChildComponent(0)->setBounds(bb);
                    } else {
                        r.c->getChildComponent(1)->setBounds(bb.removeFromRight(90));
                        bb.removeFromRight(6);
                        r.c->getChildComponent(0)->setBounds(bb);
                    }
                }
            }
            y += r.h;
        }
        left.setSize(w, y + 16);
        left.repaint();
    }
    // section titles and row labels are painted on the left panel
    void paintLeft(juce::Graphics& g) {
        const auto& p = pal();
        const int w = left.getWidth();
        int y = 8;
        for (auto& r : rows) {
            if (r.section) {
                g.setFont(uiFont(13.0f, true)); g.setColour(p.ink);
                g.drawText(r.label, 16, y + 8, w - 32, 24, juce::Justification::centredLeft, true);
                g.setColour(p.ln); g.fillRect(16, y + 35, w - 32, 1);
            } else if (r.label.isNotEmpty()) {
                g.setFont(uiFont(12.0f)); g.setColour(p.ink);
                g.drawText(r.label, 16, y + 2, 164, std::min(r.h - 4, 30), juce::Justification::centredLeft, true);
            }
            y += r.h;
        }
    }

    // ---- the preview ----
    void timerCallback() override { stopTimer(); updatePreview(); }
    void updatePreview() {
        if (!cur) return;
        const juce::String html = host.sheetHtml ? host.sheetHtml(*cur) : juce::String();
        pages.pages.clear();
        if (html.isEmpty()) pages.message = T("No preview.");
        else if (pdfAvailable()) {
            juce::MemoryBlock pdf; juce::String err;
            if (htmlToPdf(html, cur->paper, cur->marginMm, pdf, err)) pdfToImages(pdf, 1.5f, pages.pages);
            else pages.message = T(err);
        } else if (previewRenderer()) previewRenderer()(html, *cur, pages.pages);
        else pages.message = T("The preview shows the PDF; it needs macOS.");
        resizePages();
    }
    void resizePages() {
        const int w = rightView.getWidth() - rightView.getScrollBarThickness();
        pages.setSize(w, pages.heightFor(w));
        pages.repaint();
    }

    std::unique_ptr<juce::FileChooser> chooser;

    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        g.fillAll(p.pn);
        g.setColour(p.ln);
        g.fillRect(leftView.getRight(), leftView.getY(), 1, leftView.getHeight());
        g.fillRect(0, 56, getWidth(), 1);
    }
    void resized() override {
        auto r = getLocalBounds();
        auto top = r.removeFromTop(56).reduced(16, 12);
        const bool studio = host.getStudio && host.getStudio();
        kindFb.setVisible(!studio); kindRep.setVisible(!studio);
        if (!studio) { kindFb.setBounds(top.removeFromLeft(130)); kindRep.setBounds(top.removeFromLeft(110)); top.removeFromLeft(16); }
        // as wide as their words in MARK's language
        auto bw = [](juce::TextButton& b, int min) { return std::max(min, juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), b.getButtonText()) + 28); };
        resetBtn.setBounds(top.removeFromRight(bw(resetBtn, 72))); top.removeFromRight(6);
        deleteBtn.setBounds(top.removeFromRight(bw(deleteBtn, 72))); top.removeFromRight(6);
        renameBtn.setBounds(top.removeFromRight(bw(renameBtn, 96))); top.removeFromRight(6);
        saveAs.setBounds(top.removeFromRight(bw(saveAs, 100))); top.removeFromRight(10);
        templ.setBounds(top.withWidth(std::min(top.getWidth(), 260)));
        r.removeFromTop(1);
        leftView.setBounds(r.removeFromLeft(juce::jlimit(420, 520, getWidth() * 45 / 100)));
        r.removeFromLeft(1);
        rightView.setBounds(r);
        layoutLeft();
        resizePages();
    }
};

} // namespace

std::unique_ptr<juce::Component> makeSheetsPage(SettingsHost& host) { return std::make_unique<SheetsPage>(host); }

int& sheetEditorStartBlockForTests() { static int i = -1; return i; }

void setSheetPreviewRendererForTests(std::function<bool(const juce::String&, const SheetLayout&, std::vector<juce::Image>&)> f) { previewRenderer() = std::move(f); }

} // namespace mark
