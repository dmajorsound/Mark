#include "QuickSetup.h"
#include <algorithm>
#include "Lang.h"
#include "Settings.h"
#include "Theme.h"

namespace mark {

// the tiles: one thing to evaluate each, and the checks behind it
const std::vector<QuickSetup::Tile>& QuickSetup::tiles() {
    static const std::vector<Tile> t = {
        { N("File format"),        N("Sample rate, bit depth and channels as set below"),              { "rate", "bits", "channels" } },
        { N("Loudness"),           N("Integrated loudness, loudness range and loudest moment against the standard below"), { "lufs", "lra", "stmax" } },
        { N("True peak"),          N("True peak at most the value set below"),                         { "tp" } },
        { N("Clipping, dropouts"), N("Clipping, digital silence inside the mix, broken data"),         { "clip", "gaps", "data" } },
        { N("Stereo or multi-mono"), N("Interleaved stereo, multi-mono (L and R files) or mono as stereo"), { "stfmt", "stereo" } },
        { N("Copies"),             N("The same or almost the same audio in two submissions, from the similarity set below"), { "dup" } },
        { N("Sync to picture"),    N("Offset to the reference or the guide track, 2-pop against the flash frame, hints where a transient misses a picture event"), { "sync" } },
        { N("M&E: no dialogue"),   N("Searches the mix for speech (M&E deliveries)"),                  { "me" } },
        { N("Music cut"),          N("Hints: beats that jump at a cut, and whether the music loops cleanly"), { "music" } },
        { N("Speech: sense"),      N("Hints: sense and grammar of every sentence, German and English (language model on this computer)"), { "sense" } },
    };
    return t;
}

static const double kLufs[] = { -23.0, -24.0, -27.0, -16.0, -14.0 };

QuickSetup::QuickSetup(Library& l) : lib(l) {
    quickBtn.setButtonText(T("Quick selection")); presetBtn.setButtonText(T("Exercise preset"));
    quickBtn.setClickingTogglesState(false); presetBtn.setClickingTogglesState(false);
    quickBtn.setConnectedEdges(juce::Button::ConnectedOnRight); presetBtn.setConnectedEdges(juce::Button::ConnectedOnLeft);
    quickBtn.getProperties().set("hint", "Choose here what is evaluated in this session (nothing else is loaded)");
    presetBtn.getProperties().set("hint", "Evaluate with a saved exercise preset (Settings › Presets)"_u);
    quickBtn.onClick = [this] { lib.setPreset(lib.quickIndex()); refresh(); if (onChanged) onChanged(); };
    presetBtn.onClick = [this] {
        // the first saved exercise preset (or the one used last)
        for (int i = 0; i < (int)lib.presets().size(); ++i)
            if (!lib.presets()[(size_t)i].quick) { lib.setPreset(i); break; }
        refresh(); if (onChanged) onChanged();
    };
    for (auto* b : { &quickBtn, &presetBtn }) addAndMakeVisible(*b);

    for (const auto& t : tiles()) {
        auto* b = tileBtns.add(new juce::TextButton(T(t.name)));
        b->setClickingTogglesState(true);
        b->getProperties().set("hint", T(t.hint));
        b->onClick = [this, b, checks = t.checks] {
            const bool on = b->getToggleState();
            apply([&](Preset& p) {
                if (checks.size() == 1 && checks[0] == "me") { p.meCheck = on; return; }   // M&E is a mode, not a filter
                if (checks.size() == 1 && checks[0] == "music") { p.musicCheck = on; return; }   // the extra analyses
                if (checks.size() == 1 && checks[0] == "sense") { p.senseCheck = on; return; }
                if (checks.size() == 1 && checks[0] == "sync") { p.syncCheck = on; if (on && p.material == 0) p.material = 1; return; }
                for (auto& c : checks) {
                    auto it = std::find(p.disabledChecks.begin(), p.disabledChecks.end(), c);
                    if (on && it != p.disabledChecks.end()) p.disabledChecks.erase(it);
                    if (!on && it == p.disabledChecks.end()) p.disabledChecks.push_back(c);
                }
            });
        };
        addAndMakeVisible(b);
    }
    // what the sync is judged by: one switch per method (only while the sync tile is on)
    {
        const char* names[5] = { N("Reference"), N("2-pop"), N("Transients"), N("Movement"), N("AI picture") };
        const char* hints[5] = { N("The whole sound against the reference mix or the guide track of the exercise video"), N("The 2-pop against the flash frame"),
                                 N("Hints: cuts in the picture against the transients of the sound"), N("Hints: hits and sudden movements in the picture against the sound"),
                                 N("Hints: the Mac recognises what the picture shows and what is heard, and marks things without a fitting sound (takes longer)") };
        for (int i = 0; i < 5; ++i) {
            auto& b = syncBy[i];
            b.setButtonText(T(names[i]));
            b.getProperties().set("hint", T(hints[i]));
            b.setClickingTogglesState(true);
            b.onClick = [this, i] {
                const bool on = syncBy[i].getToggleState();
                apply([i, on](Preset& p) { (i == 0 ? p.syncByReference : i == 1 ? p.syncByPop : i == 2 ? p.syncByTransients : i == 3 ? p.syncByContent : p.syncByAI) = on; });
            };
            addAndMakeVisible(b);
        }
    }
    for (auto [lab, text] : { std::pair<juce::Label*, const char*> { &syncByLabel, N("Sync judged by") }, { &chLabel, N("Channels") }, { &rtLabel, N("Sample rate") }, { &ldLabel, N("Standard") }, { &ptLabel, N("Points") }, { &passLabel, N("passed from") },
                              { &matLabel, N("Handed in") }, { &tpLabel, N("True peak") }, { &tpUnit, "dBTP" }, { &cpLabel, N("Copies from") }, { &cpUnit, "%" }, { &syLabel, N("Sync within") }, { &syUnit, N("frames") } }) {
        lab->setText(juce::String(text) == "dBTP" || juce::String(text) == "%" ? juce::String(text) : T(text), juce::dontSendNotification);   // i18n: no (units)
        lab->setFont(uiFont(12.5f));
        lab->setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(lab);
    }
    channels.addItemList({ T("any"), T("Mono"), T("Stereo"), "5.1" }, 1);   // i18n: no (5.1)
    channels.getProperties().set("hint", "The channels the files must have");
    channels.onChange = [this] { const int i = channels.getSelectedItemIndex(); apply([i](Preset& p) { p.channels = i == 0 ? 0 : i == 1 ? 1 : i == 2 ? 2 : 6; }); };
    // the sample rate the files must have (exactly; "any": not checked), the same list as in the criteria window
    rate.addItemList(sampleRateNames(), 1);
    rate.getProperties().set("hint", "The sample rate the files must have: only exactly this rate passes");
    rate.onChange = [this] { const int i = rate.getSelectedItemIndex(); if (i >= 0) apply([i](Preset& p) { p.sampleRate = sampleRateAt(i); }); };
    // "None" first: the loudness is not evaluated (as the loudness tile off); a standard switches it on again
    loudness.addItem(T("None"), 1);
    loudness.addItemList({ "EBU R128 -23 LUFS", "ATSC A/85 -24 LKFS", "Netflix -27 LKFS", T("Streaming -16 LUFS"), T("Web -14 LUFS") }, 2);   // i18n: no (standards)
    loudness.getProperties().set("hint", "The loudness target; None: the loudness is not evaluated (integrated, range, loudest moment)");
    loudness.onChange = [this] {
        const int i = loudness.getSelectedItemIndex();
        if (i < 0) return;
        apply([i](Preset& p) {
            for (const char* id : { "lufs", "lra", "stmax" }) {
                auto it = std::find(p.disabledChecks.begin(), p.disabledChecks.end(), std::string(id));
                if (i == 0 && it == p.disabledChecks.end()) p.disabledChecks.push_back(id);
                if (i > 0 && it != p.disabledChecks.end()) p.disabledChecks.erase(it);
            }
            if (i > 0) p.targetLufs = kLufs[i - 1];
        });
    };
    // what is handed in, and the exercise video every file is checked against
    material.addItemList({ T("Audio only"), T("Audio with picture"), T("Audio, REAPER session and picture") }, 1);
    material.getProperties().set("hint", "What the students hand in. With picture: a video as the submission, or one exercise video for all files");
    material.onChange = [this] { const int i = material.getSelectedItemIndex(); if (i >= 0) apply([i](Preset& p) { p.material = i; }); refresh(); };
    addAndMakeVisible(material);
    videoBtn.getProperties().set("hint", "The exercise video: the picture for every file, and its guide track for the sync check. Click again to change or remove it");
    videoBtn.onClick = [this] { chooseVideo(); };
    addAndMakeVisible(videoBtn);
    criteriaBtn.setButtonText(T("Assessment criteria ..."));
    criteriaBtn.getProperties().set("hint", "Every value of this selection in one window: the assignment text, limits of the checks, points criteria, deductions");
    criteriaBtn.onClick = [this] { if (onCriteria) onCriteria(); };
    addAndMakeVisible(criteriaBtn);
    for (auto* e : { &truePeak, &copies, &syncTol }) {
        e->setInputRestrictions(5, "-0123456789.,");
        e->setJustification(juce::Justification::centred);
        e->setFont(monoFont(13.0f));
        addAndMakeVisible(e);
    }
    truePeak.getProperties().set("hint", "True peak at most (dBTP); up to 1 dB above it is a warning, beyond that a fail");
    copies.getProperties().set("hint", "Two submissions are reported as alike from this similarity (80-100 %; 100: only identical audio)");
    syncTol.getProperties().set("hint", "Sync: pass within this many frames; up to twice that a warning, beyond a fail");
    auto value = [](juce::TextEditor& e) { return e.getText().replaceCharacter(',', '.').getDoubleValue(); };
    truePeak.onTextChange = [this, value] { if (truePeak.getText().containsAnyOf("0123456789")) { const double v = std::min(0.0, value(truePeak)); apply([v](Preset& p) { p.truePeakMax = v; p.truePeakWarn = std::min(0.0, v + 1.0); }); } };
    copies.onTextChange = [this, value] { const double v = value(copies); if (v >= 80.0 && v <= 100.0) apply([v](Preset& p) { p.dupPercent = v; }); };
    syncTol.onTextChange = [this, value] { const double v = value(syncTol); if (v >= 0.5 && v <= 10.0) apply([v](Preset& p) { p.syncTolFrames = v; }); };
    for (auto* e : { &maxPoints, &passPoints }) {
        e->setInputRestrictions(4, "0123456789.,");
        e->setJustification(juce::Justification::centred);
        e->setFont(monoFont(13.0f));
        addAndMakeVisible(e);
    }
    maxPoints.getProperties().set("hint", "Points for an exercise (maximum)");
    passPoints.getProperties().set("hint", "Passed from this many points (more than half: 3 of 5)");
    maxPoints.onTextChange = [this] { const double v = maxPoints.getText().replaceCharacter(',', '.').getDoubleValue(); if (v > 0) apply([v](Preset& p) { p.grading.mode = Grading::Mode::Points; p.grading.pointsMax = v; }); };
    passPoints.onTextChange = [this] { const double v = passPoints.getText().replaceCharacter(',', '.').getDoubleValue(); if (v > 0) apply([v](Preset& p) { p.grading.passPoints = v; }); };
    for (auto* c : { &channels, &rate, &loudness }) addAndMakeVisible(c);
    saveBtn.setButtonText(T("Save as preset ..."));
    saveBtn.getProperties().set("hint", "Keep this selection as a named exercise preset");
    saveBtn.onClick = [this] { saveAsPreset(); };
    addAndMakeVisible(saveBtn);
    presetBox.getProperties().set("hint", "Exercise preset · the delivery rules every file is checked against"_u);
    presetBox.onChange = [this] {
        if (updating) return;
        const int id = presetBox.getSelectedId();
        if (id > 0) { lib.setPreset(id - 1); if (onChanged) onChanged(); }
    };
    addAndMakeVisible(presetBox);
    refresh();
}

bool QuickSetup::quickMode() const {
    const int i = lib.presetIndex();
    return i < 0 || i >= (int)lib.presets().size() || lib.presets()[(size_t)i].quick;
}
Preset& QuickSetup::quick() { return const_cast<Preset&>(lib.presets()[(size_t)lib.quickIndex()]); }

void QuickSetup::apply(std::function<void(Preset&)> change) {
    if (updating) return;
    auto ps = lib.presets();
    const int q = lib.quickIndex();
    change(ps[(size_t)q]);
    savePresets(ps);
    lib.setPresets(ps, q);   // and use it: every file is checked again
    if (onChanged) onChanged();
}

void QuickSetup::saveAsPreset() {
    auto* w = new juce::AlertWindow(T("Save as preset"), T("Name of the exercise preset"), juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor("name", T("New exercise"));
    w->addButton(T("Save"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton(T("Cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<QuickSetup> self(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([self, w](int r) {
        if (!self || r != 1) return;
        const auto name = w->getTextEditorContents("name").trim();
        if (name.isEmpty()) return;
        auto ps = self->lib.presets();
        Preset p = ps[(size_t)self->lib.quickIndex()];
        p.quick = false;
        p.name = name.toStdString();
        ps.push_back(p);
        savePresets(ps);
        self->lib.setPresets(ps, (int)ps.size() - 1);   // and use it
        self->refresh();
        if (self->onChanged) self->onChanged();
    }), true);
}

void QuickSetup::chooseVideo() {
    const juce::File cur = lib.exerciseVideo();
    auto open = [this, cur] {
        chooser = std::make_shared<juce::FileChooser>(T("The exercise video"), cur, "*.mp4;*.mov;*.m4v;*.mkv;*.mxf;*.avi");
        juce::Component::SafePointer<QuickSetup> self(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self](const juce::FileChooser& fc) {
            if (!self || fc.getResult() == juce::File()) return;
            self->lib.setExerciseVideo(fc.getResult());
            self->refresh();
            if (self->onChanged) self->onChanged();
        });
    };
    if (cur == juce::File()) { open(); return; }
    juce::PopupMenu m;
    m.addItem(1, T("Choose another video ..."));
    m.addItem(2, T("Remove the exercise video"));
    juce::Component::SafePointer<QuickSetup> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(videoBtn), [self, open](int r) {
        if (!self) return;
        if (r == 1) open();
        if (r == 2) { self->lib.setExerciseVideo(juce::File()); self->refresh(); if (self->onChanged) self->onChanged(); }
    });
}

void QuickSetup::refresh() {
    if (lib.presets().empty()) return;   // (before the settings are loaded)
    updating = true;
    const bool q = quickMode();
    quickBtn.setToggleState(q, juce::dontSendNotification);
    presetBtn.setToggleState(!q, juce::dontSendNotification);
    const Preset& p = lib.presets()[(size_t)lib.quickIndex()];
    for (int i = 0; i < tileBtns.size(); ++i) {
        const auto& t = tiles()[(size_t)i];
        bool on = t.checks[0] == "me" ? p.meCheck : t.checks[0] == "sync" ? p.syncCheck : !p.isDisabled(t.checks[0]);   // (music / sense: isDisabled reads their switches)
        tileBtns[i]->setToggleState(on, juce::dontSendNotification);
        tileBtns[i]->setVisible(q);
    }
    channels.setSelectedItemIndex(p.channels == 0 ? 0 : p.channels == 1 ? 1 : p.channels == 2 ? 2 : 3, juce::dontSendNotification);
    rate.setSelectedItemIndex(sampleRateIndex(p.sampleRate), juce::dontSendNotification);
    int li = 1;   // 0 = None (the loudness is not evaluated)
    for (int i = 0; i < 5; ++i) if (std::abs(p.targetLufs - kLufs[i]) < 0.05) li = i + 1;
    if (p.isDisabled("lufs")) li = 0;
    loudness.setSelectedItemIndex(li, juce::dontSendNotification);
    if (!maxPoints.hasKeyboardFocus(true)) maxPoints.setText(juce::String(formatNumber(p.grading.pointsMax)), false);
    if (!passPoints.hasKeyboardFocus(true)) passPoints.setText(juce::String(formatNumber(p.grading.passPoints)), false);
    material.setSelectedItemIndex(p.material, juce::dontSendNotification);
    const juce::File video = lib.exerciseVideo();
    videoBtn.setButtonText(video == juce::File() ? T("Exercise video ...") : video.getFileName());
    if (!truePeak.hasKeyboardFocus(true)) truePeak.setText(juce::String(formatNumber(p.truePeakMax)), false);
    if (!copies.hasKeyboardFocus(true)) copies.setText(juce::String(formatNumber(p.dupPercent)), false);
    if (!syncTol.hasKeyboardFocus(true)) syncTol.setText(juce::String(formatNumber(p.syncTolFrames)), false);
    for (juce::Component* c : { (juce::Component*)&channels, (juce::Component*)&rate, (juce::Component*)&rtLabel, (juce::Component*)&loudness, (juce::Component*)&chLabel, (juce::Component*)&ldLabel, (juce::Component*)&saveBtn,
                                (juce::Component*)&material, (juce::Component*)&matLabel, (juce::Component*)&criteriaBtn, (juce::Component*)&truePeak, (juce::Component*)&tpLabel, (juce::Component*)&tpUnit })
        c->setVisible(q);
    videoBtn.setVisible(q && p.material >= 1);
    for (juce::Component* c : { (juce::Component*)&copies, (juce::Component*)&cpLabel, (juce::Component*)&cpUnit }) c->setVisible(q && !studio);
    for (juce::Component* c : { (juce::Component*)&syncTol, (juce::Component*)&syLabel, (juce::Component*)&syUnit }) c->setVisible(q && p.syncCheck);
    const bool by[5] = { p.syncByReference, p.syncByPop, p.syncByTransients, p.syncByContent, p.syncByAI };
    for (int i = 0; i < 5; ++i) { syncBy[i].setToggleState(by[i], juce::dontSendNotification); syncBy[i].setVisible(q && p.syncCheck); }
    syncByLabel.setVisible(q && p.syncCheck);
    for (juce::Component* c : { (juce::Component*)&maxPoints, (juce::Component*)&passPoints, (juce::Component*)&ptLabel, (juce::Component*)&passLabel })
        c->setVisible(q && !studio);   // studio QC grades nothing
    fillPresetCombo(presetBox, lib.presets(), false);
    presetBox.setSelectedId(q ? 0 : lib.presetIndex() + 1, juce::dontSendNotification);
    presetBox.setVisible(!q);
    updating = false;
    resized();
    repaint();
}

bool QuickSetup::syncRow() const { return quickMode() && lib.presets().size() > (size_t)lib.quickIndex() && lib.presets()[(size_t)lib.quickIndex()].syncCheck; }

// the sizes of the Start page: compact buttons (Bernd: smaller buttons on the Start page)
static const int kModeH = 28, kTileRow = 30, kLineH = 28, kLineGap = 6;

int QuickSetup::preferredHeight() const {
    if (!quickMode()) return kModeH + 10 + 30;
    return kModeH + 10 + 4 * kTileRow + 4 + (syncRow() ? 5 : 4) * (kLineH + kLineGap) - kLineGap;
}

void QuickSetup::resized() {
    auto r = getLocalBounds();
    auto modes = r.removeFromTop(kModeH).withSizeKeepingCentre(std::min(r.getWidth(), 300), kModeH);
    quickBtn.setBounds(modes.removeFromLeft(modes.getWidth() / 2));
    presetBtn.setBounds(modes);
    r.removeFromTop(10);
    if (!quickMode()) { presetBox.setBounds(r.removeFromTop(30)); return; }
    // tiles: rows of three (the German names are long); the last row ends with the criteria window
    const int n = 3;
    for (int row = 0; row < 4; ++row) {
        auto line = r.removeFromTop(kTileRow).withTrimmedBottom(4);
        const int first = row * n;
        const int w = (line.getWidth() - (n - 1) * 6) / n;
        for (int k = 0; k < n && first + k < tileBtns.size(); ++k) tileBtns[first + k]->setBounds(line.removeFromLeft(w)), line.removeFromLeft(6);
        if (row == 3) criteriaBtn.setBounds(line);   // what is left of the last row
    }
    r.removeFromTop(4);
    auto label = [](juce::Rectangle<int>& line, juce::Label& l) { l.setJustificationType(juce::Justification::centredLeft); l.setBounds(line.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(uiFont(12.5f), l.getText()) + 12)); };
    // what is handed in, and the exercise video
    auto line = r.removeFromTop(kLineH);
    label(line, matLabel); material.setBounds(line.removeFromLeft(std::min(270, line.getWidth() / 2))); line.removeFromLeft(10);
    videoBtn.setBounds(line);
    r.removeFromTop(kLineGap);
    // channels, sample rate and loudness standard
    line = r.removeFromTop(kLineH);
    label(line, chLabel); channels.setBounds(line.removeFromLeft(100)); line.removeFromLeft(14);
    label(line, rtLabel); rate.setBounds(line.removeFromLeft(100)); line.removeFromLeft(14);
    label(line, ldLabel); loudness.setBounds(line);
    r.removeFromTop(kLineGap);
    // the values of the tiles: true peak, copies, sync
    line = r.removeFromTop(kLineH);
    label(line, tpLabel); truePeak.setBounds(line.removeFromLeft(48)); line.removeFromLeft(4); label(line, tpUnit); line.removeFromLeft(10);
    if (copies.isVisible()) { label(line, cpLabel); copies.setBounds(line.removeFromLeft(48)); line.removeFromLeft(4); label(line, cpUnit); line.removeFromLeft(10); }
    if (syncTol.isVisible()) { label(line, syLabel); syncTol.setBounds(line.removeFromLeft(40)); line.removeFromLeft(4); label(line, syUnit); }
    r.removeFromTop(kLineGap);
    // what the sync is judged by (only with the sync tile on): five switches sharing the rest of the row
    if (syncRow()) {
        line = r.removeFromTop(kLineH);
        label(line, syncByLabel);
        const int w = (line.getWidth() - 4 * 6) / 5;
        for (int i = 0; i < 5; ++i) { syncBy[i].setBounds(line.removeFromLeft(i == 4 ? line.getWidth() : w)); line.removeFromLeft(6); }
        r.removeFromTop(kLineGap);
    }
    // the points and "Save as preset"
    line = r.removeFromTop(kLineH);
    const int sw = juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), saveBtn.getButtonText()) + 28;
    saveBtn.setBounds(line.removeFromRight(sw));
    label(line, ptLabel); maxPoints.setBounds(line.removeFromLeft(48)); line.removeFromLeft(8);
    label(line, passLabel); passPoints.setBounds(line.removeFromLeft(48));
}

void QuickSetup::paint(juce::Graphics&) {}

} // namespace mark
