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
        { N("True peak"),          N("True peak at most -1 dBTP"),                                     { "tp" } },
        { N("Clipping, dropouts"), N("Clipping, digital silence inside the mix, broken data"),         { "clip", "gaps", "data" } },
        { N("Stereo and phase"),   N("Real stereo (not mono as stereo) and phase problems"),           { "stereo", "phase" } },
        { N("5.1 layout"),         N("Channel order, LFE, centre, surrounds, fronts and the downmix"), { "layout", "lfe", "center", "surrounds", "front", "downmix" } },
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
                for (auto& c : checks) {
                    auto it = std::find(p.disabledChecks.begin(), p.disabledChecks.end(), c);
                    if (on && it != p.disabledChecks.end()) p.disabledChecks.erase(it);
                    if (!on && it == p.disabledChecks.end()) p.disabledChecks.push_back(c);
                }
            });
        };
        addAndMakeVisible(b);
    }
    for (auto [lab, text] : { std::pair<juce::Label*, const char*> { &chLabel, N("Channels") }, { &ldLabel, N("Standard") }, { &ptLabel, N("Points") }, { &passLabel, N("passed from") } }) {
        lab->setText(T(text), juce::dontSendNotification);
        lab->setFont(uiFont(12.5f));
        lab->setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(lab);
    }
    channels.addItemList({ T("any"), T("Mono"), T("Stereo"), "5.1" }, 1);   // i18n: no (5.1)
    channels.getProperties().set("hint", "The channels the files must have");
    channels.onChange = [this] { const int i = channels.getSelectedItemIndex(); apply([i](Preset& p) { p.channels = i == 0 ? 0 : i == 1 ? 1 : i == 2 ? 2 : 6; }); };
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
    for (auto* c : { &channels, &loudness }) addAndMakeVisible(c);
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

void QuickSetup::refresh() {
    if (lib.presets().empty()) return;   // (before the settings are loaded)
    updating = true;
    const bool q = quickMode();
    quickBtn.setToggleState(q, juce::dontSendNotification);
    presetBtn.setToggleState(!q, juce::dontSendNotification);
    const Preset& p = lib.presets()[(size_t)lib.quickIndex()];
    for (int i = 0; i < tileBtns.size(); ++i) {
        const auto& t = tiles()[(size_t)i];
        bool on = t.checks[0] == "me" ? p.meCheck : !p.isDisabled(t.checks[0]);   // (music / sense: isDisabled reads their switches)
        tileBtns[i]->setToggleState(on, juce::dontSendNotification);
        tileBtns[i]->setVisible(q);
    }
    channels.setSelectedItemIndex(p.channels == 0 ? 0 : p.channels == 1 ? 1 : p.channels == 2 ? 2 : 3, juce::dontSendNotification);
    int li = 1;   // 0 = None (the loudness is not evaluated)
    for (int i = 0; i < 5; ++i) if (std::abs(p.targetLufs - kLufs[i]) < 0.05) li = i + 1;
    if (p.isDisabled("lufs")) li = 0;
    loudness.setSelectedItemIndex(li, juce::dontSendNotification);
    if (!maxPoints.hasKeyboardFocus(true)) maxPoints.setText(juce::String(formatNumber(p.grading.pointsMax)), false);
    if (!passPoints.hasKeyboardFocus(true)) passPoints.setText(juce::String(formatNumber(p.grading.passPoints)), false);
    for (juce::Component* c : { (juce::Component*)&channels, (juce::Component*)&loudness, (juce::Component*)&chLabel, (juce::Component*)&ldLabel, (juce::Component*)&saveBtn })
        c->setVisible(q);
    for (juce::Component* c : { (juce::Component*)&maxPoints, (juce::Component*)&passPoints, (juce::Component*)&ptLabel, (juce::Component*)&passLabel })
        c->setVisible(q && !studio);   // studio QC grades nothing
    fillPresetCombo(presetBox, lib.presets(), false);
    presetBox.setSelectedId(q ? 0 : lib.presetIndex() + 1, juce::dontSendNotification);
    presetBox.setVisible(!q);
    updating = false;
    resized();
    repaint();
}

int QuickSetup::preferredHeight() const { return quickMode() ? 34 + 12 + 3 * 38 + 4 + 32 + 8 + 32 : 34 + 12 + 34; }

void QuickSetup::resized() {
    auto r = getLocalBounds();
    auto modes = r.removeFromTop(34).withSizeKeepingCentre(std::min(r.getWidth(), 360), 34);
    quickBtn.setBounds(modes.removeFromLeft(modes.getWidth() / 2));
    presetBtn.setBounds(modes);
    r.removeFromTop(12);
    if (!quickMode()) { presetBox.setBounds(r.removeFromTop(34)); return; }
    // tiles: three rows of three (the German names are long)
    for (int row = 0; row < 3; ++row) {
        auto line = r.removeFromTop(38).withTrimmedBottom(6);
        const int n = 3, first = row * 3;
        const int w = (line.getWidth() - (n - 1) * 8) / n;
        for (int k = 0; k < n && first + k < tileBtns.size(); ++k) tileBtns[first + k]->setBounds(line.removeFromLeft(w)), line.removeFromLeft(8);
    }
    r.removeFromTop(4);
    // channels and loudness standard; then the points and "Save as preset"
    auto line = r.removeFromTop(32);
    auto label = [&](juce::Label& l) { l.setBounds(line.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(uiFont(12.5f), l.getText()) + 12)); };
    chLabel.setJustificationType(juce::Justification::centredLeft); ptLabel.setJustificationType(juce::Justification::centredLeft);
    label(chLabel); channels.setBounds(line.removeFromLeft(110)); line.removeFromLeft(18);
    label(ldLabel); loudness.setBounds(line);
    r.removeFromTop(8);
    line = r.removeFromTop(32);
    const int sw = juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), saveBtn.getButtonText()) + 28;
    saveBtn.setBounds(line.removeFromRight(sw));
    label(ptLabel); maxPoints.setBounds(line.removeFromLeft(48)); line.removeFromLeft(8);
    label(passLabel); passPoints.setBounds(line.removeFromLeft(48));
}

void QuickSetup::paint(juce::Graphics&) {}

} // namespace mark
