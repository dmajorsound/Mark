#include "MainComponent.h"
#include "MarkData.h"

#ifndef MARK_VERSION_STRING
 #define MARK_VERSION_STRING "0.0.0"
#endif

namespace mark {

static const char* kDefaultHint = "Point at any control to see what it does. Press ? for all shortcuts.";

// ---------------------------------------------------------------------------------------------------------------------
// Shortcuts overlay ("?")
namespace {
struct ShortcutsOverlay : juce::Component {
    std::function<void()> onClose;
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        g.fillAll(juce::Colours::black.withAlpha(0.45f));
        auto card = getLocalBounds().withSizeKeepingCentre(std::min(760, getWidth() - 40), std::min(470, getHeight() - 40));
        drawPanel(g, card.toFloat(), p.pn);
        auto in = card.reduced(24, 18);
        g.setFont(uiFont(16.0f, true)); g.setColour(p.ink);
        g.drawText("Keyboard shortcuts", in.removeFromTop(28), juce::Justification::centredLeft, false);
        g.setFont(uiFont(11.5f)); g.setColour(p.mu);
        g.drawText("Click anywhere or press Esc to close", in.removeFromTop(18), juce::Justification::centredLeft, false);
        in.removeFromTop(10);
#if JUCE_MAC
        const juce::String cmd = "Cmd", opt = "Option";
#else
        const juce::String cmd = "Ctrl", opt = "Alt";
#endif
        const std::vector<std::pair<juce::String, juce::String>> left = {
            { "Space", "Play / stop" }, { "Shift Space", "Play from the start" }, { "Home / End", "Playhead to start / end" },
            { "T  or  +", "Zoom in (time)" }, { "R  or  -", "Zoom out (time)" }, { opt + " +  /  " + opt + " -", "Zoom the height" },
            { "Comma / Period", "Previous / next marker" }, { opt + " 1 / " + opt + " 2", "Wave view / X-ray view" },
            { opt + " ]  /  " + opt + " [", "Next / previous colour preset" } };
        const std::vector<std::pair<juce::String, juce::String>> right = {
            { "M", "Marker at the playhead" }, { "E", "Edit the marker text" }, { "I", "Ignore / use the marker" },
            { "Delete", "Remove a hand-set marker" }, { cmd + " O", "Open files" }, { cmd + " E", "Export REAPER markers" },
            { cmd + " C", "Copy the findings as text" }, { "?", "This list" } };
        auto colL = in.removeFromLeft(in.getWidth() / 2 - 10);
        in.removeFromLeft(20);
        auto drawCol = [&](juce::Rectangle<int> col, const std::vector<std::pair<juce::String, juce::String>>& rows) {
            for (const auto& r : rows) {
                auto row = col.removeFromTop(34);
                auto key = row.removeFromLeft(150).withSizeKeepingCentre(150, 24);
                const int kw = juce::GlyphArrangement::getStringWidthInt(monoFont(11.5f), r.first) + 16;
                auto cap = key.withWidth(std::min(150, kw)).toFloat();
                g.setColour(p.btn); g.fillRoundedRectangle(cap, 6.0f);
                g.setColour(p.ln); g.drawRoundedRectangle(cap.reduced(0.5f), 6.0f, 1.0f);
                g.setFont(monoFont(11.5f)); g.setColour(p.ink);
                g.drawText(r.first, cap, juce::Justification::centred, false);
                g.setFont(uiFont(12.5f)); g.setColour(p.ink);
                g.drawText(r.second, row.withTrimmedLeft(10), juce::Justification::centredLeft, true);
            }
        };
        drawCol(colL, left);
        drawCol(in, right);
    }
    void mouseUp(const juce::MouseEvent&) override { if (onClose) onClose(); }
};
}

// ---------------------------------------------------------------------------------------------------------------------
MainComponent::MainComponent(bool withAudioDevice) : player(withAudioDevice) {
    juce::PropertiesFile::Options o;
    o.applicationName = "MARK"; o.folderName = "dmajorsound"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";
    settings.setStorageParameters(o);
    loadSettings();
    juce::Desktop::getInstance().addDarkModeSettingListener(this);
    applyTheme();
    setLookAndFeel(&lnf);

    icon = juce::Drawable::createFromImageData(MarkData::MARK_icon_svg, (size_t)MarkData::MARK_icon_svgSize);
    dmLogo = juce::ImageCache::getFromMemory(MarkData::dm_logo_png, MarkData::dm_logo_pngSize);
    dmLogoWhite = juce::ImageCache::getFromMemory(MarkData::dm_logo_white_png, MarkData::dm_logo_white_pngSize);

    auto setup = [this](juce::TextButton& b, const juce::String& hintText) {
        b.getProperties().set("hint", hintText);
        b.setWantsKeyboardFocus(false);
        addAndMakeVisible(b);
    };
    setup(tabStart, "Start · drop the files of an exercise, choose the preset"_u);
    setup(tabReview, "Review · listen, mark and check"_u);
    setup(tabFinish, "Finish · export the markers for REAPER, copy the findings"_u);
    tabStart.setConnectedEdges(juce::Button::ConnectedOnRight);
    tabReview.setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    tabFinish.setConnectedEdges(juce::Button::ConnectedOnLeft);
    tabStart.onClick = [this] { showPage(Page::Start); };
    tabReview.onClick = [this] { showPage(Page::Review); };
    tabFinish.onClick = [this] { showPage(Page::Finish); };
#if JUCE_MAC
    setup(viewWave, "Wave view · waveform and loudness curve. Option 1"_u);
    setup(viewXray, "X-ray view · spectrogram like an X-ray film. Option 2, colour presets Option ] / ["_u);
#else
    setup(viewWave, "Wave view · waveform and loudness curve. Alt 1"_u);
    setup(viewXray, "X-ray view · spectrogram like an X-ray film. Alt 2, colour presets Alt ] / ["_u);
#endif
    viewWave.setConnectedEdges(juce::Button::ConnectedOnRight);
    viewXray.setConnectedEdges(juce::Button::ConnectedOnLeft);
    viewWave.onClick = [this] { view.setMode(Viewer::Mode::Wave); saveSettings(); refreshAll(); };
    viewXray.onClick = [this] { view.setMode(Viewer::Mode::Xray); saveSettings(); refreshAll(); };
    setup(help, "Help · all keyboard shortcuts. Press ?"_u);
    help.onClick = [this] { showShortcuts(true); };

    setup(prev, "Previous marker · comma"_u);
    setup(playBtn, "Play / stop · Space toggles, Shift Space plays from the start"_u);
    setup(next, "Next marker · period"_u);
    prev.getProperties().set("icon", "prev");
    next.getProperties().set("icon", "next"); next.getProperties().set("iconAfter", true);
    playBtn.getProperties().set("icon", "play"); playBtn.getProperties().set("primary", true);
    prev.onClick = [this] { jumpFinding(-1); };
    next.onClick = [this] { jumpFinding(1); };
    playBtn.onClick = [this] { player.toggle(); };
    setup(zoomOut, "Zoom out · R or -"_u);
    setup(zoomIn, "Zoom in · T or +"_u);
    zoomOut.setConnectedEdges(juce::Button::ConnectedOnRight);
    zoomIn.setConnectedEdges(juce::Button::ConnectedOnLeft);
    zoomOut.onClick = [this] { view.zoomTime(1.0 / 1.6); };
    zoomIn.onClick = [this] { view.zoomTime(1.6); };
    setup(addMarker, "Marker at the playhead · M, then type the note"_u);
    setup(ignore, "Ignore the selected marker · I. It stays in the list but not in the export"_u);
    addMarker.onClick = [this] { addMarkerAtPlayhead(); };
    ignore.onClick = [this] { toggleIgnore(); };

    setup(chooseBtn, "Choose the files or the folder of the exercise · several at once is fine"_u);
    chooseBtn.getProperties().set("primary", true);
    chooseBtn.onClick = [this] { chooseFiles(); };
    setup(exportBtn, "Saves the markers of the selected file as a CSV for REAPER (Region/Marker Manager, Import)");
    exportBtn.getProperties().set("primary", true);
    exportBtn.onClick = [this] { exportMarkers(); };
    setup(copyBtn, "Copies the findings and markers of the selected file as text");
    copyBtn.onClick = [this] { copyFindings(); };

    for (int i = 0; i < (int)lib.presets().size(); ++i) startPreset.addItem(lib.presets()[(size_t)i].name, i + 1);
    startPreset.setSelectedId(lib.presetIndex() + 1, juce::dontSendNotification);
    startPreset.onChange = [this] { lib.setPreset(startPreset.getSelectedId() - 1); saveSettings(); };
    startPreset.getProperties().set("hint", "Exercise preset · the delivery rules every file is checked against"_u);
    addAndMakeVisible(startPreset);

    timeDisplay.text = [this] { return juce::String(formatTimecode(player.position(), fps)); };
    timeDisplay.getProperties().set("hint", "Playhead · timecode at 25 fps"_u);
    addAndMakeVisible(timeDisplay);
    addAndMakeVisible(view);
    view.getProperties().set("hint", "Viewer · click to set the playhead, drag a hand-set marker to move it, Cmd + wheel zooms"_u);
    view.setFps(fps);
    addAndMakeVisible(work);
    addAndMakeVisible(findings);
    addAndMakeVisible(markers);
    markers.fps = fps;

    lib.onChange = [this] { refreshAll(); };
    work.onSelect = [this](int i) { selectFile(i); };
    findings.onPreset = [this](int i) { lib.setPreset(i); saveSettings(); };
    findings.onJumpToMarker = [this](int id) {
        if (auto* it = cur()) for (auto& m : it->markers) if (m.id == id) { seek(m.time); view.setSelectedMarker(id); markers.select(id); }
    };
    markers.onSelect = [this](int id) {
        view.setSelectedMarker(id);
        if (auto* it = cur()) for (auto& m : it->markers) if (m.id == id && !player.isPlaying()) seek(m.time);
    };
    markers.onChanged = [this] { view.repaint(); grabKeyboardFocus(); };
    view.onSeek = [this](double t) { seek(t); };
    view.onSelectMarker = [this](int id) { markers.select(id); };
    view.onMoveMarker = [this](int id, double t) {
        if (auto* it = cur()) for (auto& m : it->markers) if (m.id == id) { const double len = m.end > m.time ? m.end - m.time : 0.0; m.time = t; if (len > 0) m.end = t + len; }
        markers.refresh(); view.repaint();
    };
    view.onEditMarker = [this](int id) { markers.edit(id); };

    shortcuts = std::make_unique<ShortcutsOverlay>();
    static_cast<ShortcutsOverlay*>(shortcuts.get())->onClose = [this] { showShortcuts(false); };
    addChildComponent(*shortcuts);

    addMouseListener(this, true);
    setWantsKeyboardFocus(true);
    if (withAudioDevice) updates = std::make_unique<UpdateCheck>();
#if JUCE_MAC
    if (withAudioDevice) juce::MenuBarModel::setMacMainMenu(this);
#endif
    setSize(1280, 840);
    showPage(Page::Start);
    startTimerHz(30);
}

MainComponent::~MainComponent() {
#if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu(nullptr);
#endif
    juce::Desktop::getInstance().removeDarkModeSettingListener(this);
    removeMouseListener(this);
    saveSettings();
    setLookAndFeel(nullptr);
}

// ---------------------------------------------------------------------------------------------------------------------
void MainComponent::loadSettings() {
    auto* s = settings.getUserSettings();
    const int tm = s->getIntValue("theme", 0);
    themeMode = tm == 1 ? ThemeMode::Dark : tm == 2 ? ThemeMode::Light : ThemeMode::System;
    lib.setPreset(juce::jlimit(0, (int)lib.presets().size() - 1, s->getIntValue("preset", 0)));
    view.setMode(s->getIntValue("view", 1) == 0 ? Viewer::Mode::Wave : Viewer::Mode::Xray);
    view.setColormap(s->getIntValue("colormap", 0));
}

void MainComponent::saveSettings() {
    auto* s = settings.getUserSettings();
    s->setValue("theme", themeMode == ThemeMode::Dark ? 1 : themeMode == ThemeMode::Light ? 2 : 0);
    s->setValue("preset", lib.presetIndex());
    s->setValue("view", view.getMode() == Viewer::Mode::Wave ? 0 : 1);
    s->setValue("colormap", view.getColormap());
    s->saveIfNeeded();
}

void MainComponent::setThemeMode(ThemeMode m) { themeMode = m; saveSettings(); applyTheme(); }

void MainComponent::applyTheme() {
    const bool dark = themeMode == ThemeMode::Dark || (themeMode == ThemeMode::System && juce::Desktop::getInstance().isDarkModeActive());
    setDarkPalette(dark);
    lnf.refresh();
    juce::LookAndFeel::setDefaultLookAndFeel(&lnf);
    sendLookAndFeelChange();
    refreshAll();
}

void MainComponent::darkModeSettingChanged() { if (themeMode == ThemeMode::System) applyTheme(); }

void MainComponent::refreshAll() {
    Item* it = cur();
    if (it && it->audio != playerAudio) {
        const double keep = it->audio && playerAudio == nullptr ? 0.0 : player.position();
        juce::ignoreUnused(keep);
        player.setAudio(it->audio);
        playerAudio = it->audio;
    } else if (!it && playerAudio) { player.setAudio(nullptr); playerAudio.reset(); }
    view.setItem(it);
    view.setTarget(lib.presets()[(size_t)lib.presetIndex()].targetLufs);
    work.refresh();
    findings.refresh();
    markers.refresh();
    startPreset.setSelectedId(lib.presetIndex() + 1, juce::dontSendNotification);
    viewWave.setToggleState(view.getMode() == Viewer::Mode::Wave, juce::dontSendNotification);
    viewXray.setToggleState(view.getMode() == Viewer::Mode::Xray, juce::dontSendNotification);
    const bool have = it && it->state == Item::State::Ready;
    exportBtn.setEnabled(have);
    copyBtn.setEnabled(have);
    repaint();
}

void MainComponent::showPage(Page p) {
    page = p;
    tabStart.setToggleState(p == Page::Start, juce::dontSendNotification);
    tabReview.setToggleState(p == Page::Review, juce::dontSendNotification);
    tabFinish.setToggleState(p == Page::Finish, juce::dontSendNotification);
    const bool review = p == Page::Review;
    for (juce::Component* c : { (juce::Component*)&view, (juce::Component*)&work, (juce::Component*)&findings, (juce::Component*)&markers,
                                (juce::Component*)&prev, (juce::Component*)&timeDisplay, (juce::Component*)&playBtn, (juce::Component*)&next, (juce::Component*)&zoomOut,
                                (juce::Component*)&zoomIn, (juce::Component*)&addMarker, (juce::Component*)&ignore,
                                (juce::Component*)&viewWave, (juce::Component*)&viewXray })
        c->setVisible(review);
    chooseBtn.setVisible(p == Page::Start);
    startPreset.setVisible(p == Page::Start);
    exportBtn.setVisible(p == Page::Finish);
    copyBtn.setVisible(p == Page::Finish);
    resized();
    refreshAll();
    grabKeyboardFocus();
}

void MainComponent::showShortcuts(bool show) {
    shortcuts->setBounds(getLocalBounds());
    shortcuts->setVisible(show);
    if (show) shortcuts->toFront(false);
    grabKeyboardFocus();
}

void MainComponent::selectFile(int i) {
    player.stop();
    lib.select(i);
    player.setPosition(0.0);
    refreshAll();
    grabKeyboardFocus();
}

void MainComponent::seek(double t) {
    player.setPosition(t);
    view.setPlayhead(player.position(), false);
    timeDisplay.repaint();
}

// ---------------------------------------------------------------------------------------------------------------------
void MainComponent::addMarkerAtPlayhead() {
    Item* it = cur();
    if (!it || it->state != Item::State::Ready) return;
    Marker m;
    m.id = it->nextMarkerId++;
    m.time = player.position();
    m.status = Status::Warn;
    m.text = "Note";
    it->markers.push_back(m);
    std::stable_sort(it->markers.begin(), it->markers.end(), [](const Marker& a, const Marker& b) { return a.time < b.time; });
    markers.refresh();
    view.setSelectedMarker(m.id);
    markers.edit(m.id);
    view.repaint();
}

void MainComponent::toggleIgnore() {
    Item* it = cur();
    const int id = markers.selectedId();
    if (!it || id < 0) return;
    for (auto& m : it->markers) if (m.id == id) m.ignored = !m.ignored;
    markers.refresh(); view.repaint();
}

void MainComponent::deleteMarker() {
    Item* it = cur();
    const int id = markers.selectedId();
    if (!it || id < 0) return;
    for (size_t i = 0; i < it->markers.size(); ++i)
        if (it->markers[i].id == id) {
            if (it->markers[i].automatic) it->markers[i].ignored = true;   // automatic markers are only ignored
            else it->markers.erase(it->markers.begin() + (long)i);
            break;
        }
    markers.refresh(); view.repaint();
}

void MainComponent::jumpFinding(int dir) {
    Item* it = cur();
    if (!it || it->markers.empty()) return;
    const double t = player.position();
    const Marker* best = nullptr;
    for (const auto& m : it->markers) {
        if (dir > 0 && m.time > t + 0.01 && (!best || m.time < best->time)) best = &m;
        if (dir < 0 && m.time < t - 0.01 && (!best || m.time > best->time)) best = &m;
    }
    if (!best) return;
    seek(best->time);
    view.setSelectedMarker(best->id);
    markers.select(best->id);
}

void MainComponent::chooseFiles() {
    chooser = std::make_unique<juce::FileChooser>("MARK: choose the files to check", juce::File(), Library::wildcard());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories | juce::FileBrowserComponent::canSelectMultipleItems,
        [this](const juce::FileChooser& fc) {
            const auto files = fc.getResults();
            if (files.isEmpty()) return;
            lib.add(files);
            showPage(Page::Review);
        });
}

void MainComponent::exportMarkers() {
    Item* it = cur();
    if (!it || it->state != Item::State::Ready) return;
    const juce::File suggestion = it->file.getSiblingFile(it->file.getFileNameWithoutExtension() + "_MARK_markers.csv");
    chooser = std::make_unique<juce::FileChooser>("MARK: save the REAPER markers", suggestion, "*.csv");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [this](const juce::FileChooser& fc) {
            Item* item = cur();
            juce::File f = fc.getResult();
            if (!item || f == juce::File()) return;
            if (!f.hasFileExtension("csv")) f = f.withFileExtension("csv");
            const bool ok = f.replaceWithText(juce::String(reaperCsv(item->markers)), false, false, "\n");
            flash = ok ? "Saved " + f.getFileName() + " · in REAPER: View > Region/Marker Manager > Import"_u : "The file could not be saved.";
            flashUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0;
            repaint();
        });
}

void MainComponent::copyFindings() {
    Item* it = cur();
    if (!it || it->state != Item::State::Ready) return;
    juce::String t;
    t << it->file.getFileName() << "\n" << lib.presets()[(size_t)lib.presetIndex()].name << "\nQC: " << verdictText(it->verdict) << "\n\n";
    for (const auto& c : it->checks) {
        t << statusText(c.status).paddedRight(' ', 6) << c.label << ": " << c.value;
        if (!c.hint.empty()) t << " - " << c.hint;
        t << "\n";
    }
    t << "\nMarkers\n";
    int n = 0;
    for (const auto& m : it->markers) { ++n; if (!m.ignored) t << n << "  " << formatTimecode(m.time, fps) << "  " << m.text << "\n"; }
    juce::SystemClipboard::copyTextToClipboard(t);
    flash = "Findings copied";
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 3000.0;
    repaint();
}

// ---------------------------------------------------------------------------------------------------------------------
void MainComponent::timerCallback() {
    const bool playing = player.isPlaying();
    if (playing || wasPlaying) {
        view.setPlayhead(player.position(), playing);
        timeDisplay.repaint();
    }
    if (playing != wasPlaying) {
        playBtn.setButtonText(playing ? "Stop" : "Play");
        playBtn.getProperties().set("icon", playing ? "stop" : "play");
        playBtn.repaint();
        wasPlaying = playing;
    }
    // the update note in the footer (as in OLAAF): state once a frame, blink 0.7 s
    if (updates) {
        int st = UpdateCheck::state(&updTag, &updUrl);
        int dl = UpdateCheck::downloadState(nullptr, nullptr, nullptr);
        const int phase = st != 1 ? 0 : (dl == 1 ? 2 : (dl == 2 ? 3 : (dl == 3 ? 4 : 1)));
        if (phase != updatePhase || phase == 1 || phase == 2) { updatePhase = phase; repaint(footerArea()); }
    }
    if (flashUntil > 0 && juce::Time::getMillisecondCounterHiRes() > flashUntil) { flashUntil = 0; flash.clear(); repaint(footerArea()); }
}

juce::String MainComponent::hintFor(juce::Component* c) const {
    for (; c != nullptr && c != this; c = c->getParentComponent())
        if (c->getProperties().contains("hint")) return c->getProperties()["hint"].toString();
    return {};
}

void MainComponent::mouseMove(const juce::MouseEvent& e) {
    juce::String h;
    if (e.eventComponent == this) {
        const auto pos = e.getPosition();
        if (iconArea.contains(pos) || (page == Page::Start && startIconArea.contains(pos)))
            h = "MARK · click to switch the look: System / Dark / Light. Now: "_u + (themeMode == ThemeMode::System ? "System" : themeMode == ThemeMode::Dark ? "Dark" : "Light");
        else if (linkArea.contains(pos)) h = "dmajorsound.com · opens the website"_u;
        else if (updateArea.contains(pos) && updatePhase > 0) {
            const juce::String v = juce::String(updTag).trimCharactersAtStart("vV");
            h = updatePhase == 1 ? "MARK " + v + " is out. Click to download and install it - quit MARK before you click Install. Right-click: download only, the download folder, what's new."
              : updatePhase == 2 ? "Downloading MARK " + v + " to " + UpdateCheck::folder().getFullPathName() + ". The installer opens when it is there."
              : updatePhase == 3 ? "MARK " + v + " is downloaded. Click to install - quit MARK before you click Install."
                                 : "MARK " + v + " could not be downloaded. Click to try again, right-click to open the page instead.";
        }
        else if (page == Page::Start && getLocalBounds().contains(pos)) h = "Drop the student files or a whole folder anywhere in the window · WAV, AIFF, FLAC, MP3 or M4A"_u;
    } else {
        h = hintFor(e.eventComponent);
    }
    if (h != hint) { hint = h; repaint(footerArea()); }
}

void MainComponent::mouseUp(const juce::MouseEvent& e) {
    if (e.eventComponent != this) return;
    const auto pos = e.getPosition();
    if (iconArea.contains(pos) || (page == Page::Start && startIconArea.contains(pos))) {
        cycleTheme();
    } else if (linkArea.contains(pos)) {
        juce::URL("https://dmajorsound.com").launchInDefaultBrowser();
    } else if (updateArea.contains(pos) && updatePhase > 0) {
        if (e.mods.isPopupMenu()) updateMenu(); else updateClick();
    }
}

void MainComponent::cycleTheme() {
    setThemeMode(themeMode == ThemeMode::System ? ThemeMode::Dark : themeMode == ThemeMode::Dark ? ThemeMode::Light : ThemeMode::System);
    flash = juce::String("Look: ") + (themeMode == ThemeMode::System ? "System" : themeMode == ThemeMode::Dark ? "Dark" : "Light");
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 2000.0;
    repaint();
}

void MainComponent::updateClick() {
    std::string path;
    const int dl = UpdateCheck::downloadState(nullptr, &path, nullptr);
    if (UpdateCheck::assetUrl().empty()) UpdateCheck::openPage(updUrl);
    else if (dl == 2) UpdateCheck::installStart(path);
    else if (dl != 1) UpdateCheck::downloadStart(true);
}

void MainComponent::updateMenu() {
    std::string path;
    const int dl = UpdateCheck::downloadState(nullptr, &path, nullptr);
    const bool direct = !UpdateCheck::assetUrl().empty();
    const juce::File dir = UpdateCheck::folder();
    juce::PopupMenu m;
    if (dl == 2) {
        m.addItem(3, "Install now");
       #if JUCE_MAC
        m.addItem(4, "Show in Finder");
       #else
        m.addItem(4, "Show in Explorer");
       #endif
        m.addSeparator();
    } else {
        m.addItem(1, "Download and install", direct && dl != 1);
        m.addItem(2, "Download only (install later)", direct && dl != 1);
        m.addSeparator();
    }
    m.addItem(5, "Download to: " + dir.getFileName() + " ...", dl != 1);
    m.addItem(6, "What's new (release page)");
    juce::Component::SafePointer<MainComponent> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [self, path, dir](int cmd) {
        if (self == nullptr) return;
        if (cmd == 1 || cmd == 2) UpdateCheck::downloadStart(cmd == 1);
        else if (cmd == 3) UpdateCheck::installStart(path);
        else if (cmd == 4) UpdateCheck::reveal(path);
        else if (cmd == 6) UpdateCheck::openPage(self->updUrl);
        else if (cmd == 5) {
            self->chooser = std::make_unique<juce::FileChooser>("MARK: choose where updates are downloaded to", dir);
            self->chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [](const juce::FileChooser& fc) { const juce::File f = fc.getResult(); if (f.isDirectory()) UpdateCheck::setFolder(f, true); });
        }
    });
}

// ---------------------------------------------------------------------------------------------------------------------
bool MainComponent::keyPressed(const juce::KeyPress& k) {
    if (markers.isEditing()) return false;
    const auto mods = k.getModifiers();
    const int code = k.getKeyCode();
    const juce::juce_wchar ch = k.getTextCharacter();
    if (shortcuts->isVisible()) { if (code == juce::KeyPress::escapeKey || ch == '?') { showShortcuts(false); return true; } }
    if (ch == '?') { showShortcuts(true); return true; }
    if (mods.isCommandDown()) {
        if (code == 'O') { chooseFiles(); return true; }
        if (code == 'E') { exportMarkers(); return true; }
        if (code == 'C') { copyFindings(); return true; }
        return false;
    }
    if (mods.isAltDown()) {
        if (code == '1') { viewWave.triggerClick(); return true; }
        if (code == '2') { viewXray.triggerClick(); return true; }
        if (code == ']' || ch == ']') { view.setColormap(view.getColormap() + 1); saveSettings(); flash = "Colours: " + Viewer::colormapNames()[view.getColormap()]; flashUntil = juce::Time::getMillisecondCounterHiRes() + 2000.0; return true; }
        if (code == '[' || ch == '[') { view.setColormap(view.getColormap() - 1); saveSettings(); flash = "Colours: " + Viewer::colormapNames()[view.getColormap()]; flashUntil = juce::Time::getMillisecondCounterHiRes() + 2000.0; return true; }
        if (code == '+' || code == '=' || code == juce::KeyPress::numberPadAdd) { view.zoomHeight(1.4); return true; }
        if (code == '-' || code == juce::KeyPress::numberPadSubtract) { view.zoomHeight(1.0 / 1.4); return true; }
    }
    if (code == juce::KeyPress::spaceKey) {
        if (mods.isShiftDown()) { player.setPosition(0.0); player.play(); }
        else player.toggle();
        return true;
    }
    if (code == juce::KeyPress::homeKey || code == juce::KeyPress::returnKey) { seek(0.0); return true; }
    if (code == juce::KeyPress::endKey) { seek(player.length()); return true; }
    if (page != Page::Review) return false;
    const juce::juce_wchar lc = juce::CharacterFunctions::toLowerCase(ch);
    if (lc == 't' || ch == '+' || code == juce::KeyPress::numberPadAdd || ch == '=') { view.zoomTime(1.6); return true; }
    if (lc == 'r' || ch == '-' || code == juce::KeyPress::numberPadSubtract) { view.zoomTime(1.0 / 1.6); return true; }
    if (lc == 'm') { addMarkerAtPlayhead(); return true; }
    if (lc == 'i') { toggleIgnore(); return true; }
    if (lc == 'e') { if (markers.selectedId() >= 0) markers.edit(markers.selectedId()); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { deleteMarker(); return true; }
    if (ch == ',') { jumpFinding(-1); return true; }
    if (ch == '.') { jumpFinding(1); return true; }
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) {
        const int i = lib.selected() + (code == juce::KeyPress::upKey ? -1 : 1);
        if (i >= 0 && i < lib.size()) selectFile(i);
        return true;
    }
    return false;
}

bool MainComponent::isInterestedInFileDrag(const juce::StringArray& files) {
    for (auto& f : files) if (Library::canOpenOrFolder(juce::File(f))) return true;
    return false;
}

void MainComponent::filesDropped(const juce::StringArray& files, int, int) {
    dropHover = false;
    juce::Array<juce::File> fs;
    for (auto& f : files) fs.add(juce::File(f));
    lib.add(fs);
    showPage(Page::Review);
}

// ---------------------------------------------------------------------------------------------------------------------
juce::StringArray MainComponent::getMenuBarNames() { return { "File", "View", "Help" }; }

juce::PopupMenu MainComponent::getMenuForIndex(int index, const juce::String&) {
    juce::PopupMenu m;
    const bool have = cur() && cur()->state == Item::State::Ready;
    if (index == 0) {
        m.addItem(1, "Open files ...  (Cmd O)");
        m.addItem(2, "Export REAPER markers ...  (Cmd E)", have);
        m.addItem(3, "Copy findings  (Cmd C)", have);
    } else if (index == 1) {
        m.addItem(10, "Wave view", true, view.getMode() == Viewer::Mode::Wave);
        m.addItem(11, "X-ray view", true, view.getMode() == Viewer::Mode::Xray);
        juce::PopupMenu cm;
        for (int i = 0; i < 5; ++i) cm.addItem(20 + i, Viewer::colormapNames()[i], true, view.getColormap() == i);
        m.addSubMenu("X-ray colours", cm);
        m.addSeparator();
        m.addItem(30, "Look: System", true, themeMode == ThemeMode::System);
        m.addItem(31, "Look: Dark", true, themeMode == ThemeMode::Dark);
        m.addItem(32, "Look: Light", true, themeMode == ThemeMode::Light);
    } else {
        m.addItem(40, "Keyboard shortcuts  (?)");
        m.addItem(41, "dmajorsound.com");
    }
    return m;
}

void MainComponent::menuItemSelected(int id, int) {
    switch (id) {
        case 1: chooseFiles(); break;
        case 2: exportMarkers(); break;
        case 3: copyFindings(); break;
        case 10: viewWave.triggerClick(); break;
        case 11: viewXray.triggerClick(); break;
        case 30: setThemeMode(ThemeMode::System); break;
        case 31: setThemeMode(ThemeMode::Dark); break;
        case 32: setThemeMode(ThemeMode::Light); break;
        case 40: showShortcuts(true); break;
        case 41: juce::URL("https://dmajorsound.com").launchInDefaultBrowser(); break;
        default: if (id >= 20 && id < 25) { view.setColormap(id - 20); saveSettings(); } break;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
void MainComponent::resized() {
    auto r = getLocalBounds();
    auto header = r.removeFromTop(48).reduced(12, 9);
    r.removeFromBottom(30);
    iconArea = header.removeFromLeft(28).withSizeKeepingCentre(28, 28);
    header.removeFromLeft(12);
    header.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(uiFont(18.0f, true), "MARK") + 2);
    help.setBounds(header.removeFromRight(30));
    header.removeFromRight(10);
    tabFinish.setBounds(header.removeFromRight(76));
    tabReview.setBounds(header.removeFromRight(76));
    tabStart.setBounds(header.removeFromRight(76));
    header.removeFromRight(12);
    // the preset name gets what is left between the title and the view switch (drawn in paint)
    const int ctx = std::min(260, std::max(0, header.getWidth() - 160 - 22));
    header.removeFromLeft(12 + ctx + 10);
    viewWave.setBounds(header.removeFromLeft(70));
    viewXray.setBounds(header.removeFromLeft(70));

    auto body = r.reduced(10);
    if (page == Page::Review) {
        const bool slim = body.getWidth() < 1180;
        work.setBounds(body.removeFromLeft(slim ? 200 : 236));
        body.removeFromLeft(10);
        findings.setBounds(body.removeFromRight(slim ? 296 : 318));
        body.removeFromRight(10);
        auto mid = body;
        markers.setBounds(mid.removeFromBottom(std::min(190, mid.getHeight() / 3)));
        mid.removeFromBottom(10);
        auto tr = mid.removeFromBottom(30);
        mid.removeFromBottom(10);
        view.setBounds(mid);
        // transport: time left (drawn), Prev / Play / Next in the middle, Marker / Ignore and zoom right.
        // Narrow windows: the side panels get slimmer and the buttons more compact, Marker and Ignore always stay.
        const bool compact = tr.getWidth() < 760;
        const int pw = compact ? 66 : 80, plw = compact ? 88 : 96;
        auto centre = tr.withSizeKeepingCentre(pw + 6 + plw + 6 + pw, 30);
        prev.setBounds(centre.removeFromLeft(pw)); centre.removeFromLeft(6);
        playBtn.setBounds(centre.removeFromLeft(plw)); centre.removeFromLeft(6);
        next.setBounds(centre.removeFromLeft(pw));
        timeDisplay.setBounds(tr.withRight(prev.getX() - 8));
        auto right = tr.withTrimmedLeft(next.getRight() - tr.getX() + 10);
        const int mw = compact ? 72 : 76, iw = compact ? 66 : 70;
        const bool roomMarkers = right.getWidth() >= mw + 6 + iw;
        const bool roomZoom = right.getWidth() >= mw + 6 + iw + 10 + 64;
        if (roomMarkers) { ignore.setBounds(right.removeFromRight(iw)); right.removeFromRight(6); addMarker.setBounds(right.removeFromRight(mw)); right.removeFromRight(10); }
        if (roomZoom) { zoomIn.setBounds(right.removeFromRight(32)); zoomOut.setBounds(right.removeFromRight(32)); }
        ignore.setVisible(roomMarkers); addMarker.setVisible(roomMarkers);
        zoomIn.setVisible(roomZoom); zoomOut.setVisible(roomZoom);
    } else if (page == Page::Start) {
        auto card = body.withSizeKeepingCentre(std::min(620, body.getWidth() - 40), 330);
        chooseBtn.setBounds(card.getCentreX() - 80, card.getY() + 196, 160, 32);
        startPreset.setBounds(card.getX() + 150, card.getBottom() - 52, card.getWidth() - 174, 30);
    } else {
        auto card = body.reduced(20, 10).removeFromTop(136);
        exportBtn.setBounds(card.getX() + 20, card.getY() + 86, 210, 32);
        copyBtn.setBounds(card.getX() + 240, card.getY() + 86, 140, 32);
    }
    if (shortcuts) shortcuts->setBounds(getLocalBounds());
}

void MainComponent::paint(juce::Graphics& g) {
    const auto& p = pal();
    g.fillAll(p.bg);
    // ---- header ----
    auto header = getLocalBounds().removeFromTop(48);
    g.setColour(p.tb); g.fillRect(header);
    g.setColour(p.ln); g.fillRect(0, 47, getWidth(), 1);
    if (icon) icon->drawWithin(g, iconArea.toFloat(), juce::RectanglePlacement::centred, 1.0f);
    g.setFont(uiFont(18.0f, true)); g.setColour(p.ink);
    const int tx = iconArea.getRight() + 12;
    const int tw = juce::GlyphArrangement::getStringWidthInt(uiFont(18.0f, true), "MARK") + 2;
    g.drawText("MARK", tx, 0, tw, 48, juce::Justification::centredLeft, false);
    {
        const int x0 = tx + tw + 12;
        const int x1 = page == Page::Review ? viewWave.getX() - 10 : tabStart.getX() - 12;
        if (x1 - x0 > 40) {
            g.setFont(uiFont(12.5f)); g.setColour(p.mu);
            g.drawText(lib.presets()[(size_t)lib.presetIndex()].name, x0, 0, x1 - x0, 48, juce::Justification::centredLeft, true);
        }
    }
    drawFooter(g);
    if (page == Page::Start) drawStart(g);
    else if (page == Page::Finish) drawFinish(g);
}

void MainComponent::paintOverChildren(juce::Graphics& g) {
    if (dropHover) {
        g.setColour(pal().accent.withAlpha(0.12f)); g.fillRect(getLocalBounds().withTrimmedTop(48).withTrimmedBottom(30));
        g.setColour(pal().accent); g.drawRect(getLocalBounds().withTrimmedTop(48).withTrimmedBottom(30).reduced(4), 2);
    }
}

void MainComponent::drawFooter(juce::Graphics& g) {
    const auto& p = pal();
    auto f = footerArea();
    g.setColour(p.tb); g.fillRect(f);
    g.setColour(p.ln); g.fillRect(f.getX(), f.getY(), f.getWidth(), 1);
    auto in = f.reduced(12, 0);
    // right: logo at the edge, dmajorsound.com left of it, the update note left of that
    const juce::Image& logo = p.dark ? dmLogoWhite : dmLogo;
    auto logoR = in.removeFromRight(24).withSizeKeepingCentre(24, 16);
    if (logo.isValid()) g.drawImageWithin(logo, logoR.getX(), logoR.getY(), logoR.getWidth(), logoR.getHeight(), juce::RectanglePlacement::centred);
    in.removeFromRight(8);
    g.setFont(uiFont(11.0f));
    const int lw = juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f), "dmajorsound.com") + 2;
    linkArea = in.removeFromRight(lw);
    g.setColour(p.mu);
    g.drawText("dmajorsound.com", linkArea, juce::Justification::centredLeft, false);
    updateArea = {};
    if (updatePhase > 0) {
        in.removeFromRight(16);
        const juce::String v = juce::String(updTag).trimCharactersAtStart("vV");
        double prog = 0.0;
        UpdateCheck::downloadState(&prog, nullptr, nullptr);
        const juce::String t = updatePhase == 1 ? v + " is out"
                             : updatePhase == 2 ? "Downloading " + v + " ... " + (prog >= 0 ? juce::String((int)(prog * 100)) + "%" : juce::String())
                             : updatePhase == 3 ? v + " downloaded" : juce::String("Download failed");
        const int uw = juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f), t) + 14;
        updateArea = in.removeFromRight(uw);
        const bool on = std::fmod(juce::Time::getMillisecondCounterHiRes() / 700.0, 2.0) < 1.0 || updatePhase != 1;
        if (on) { g.setColour(juce::Colour(0xfff06e6e)); g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre({ (float)updateArea.getX() + 3.5f, (float)updateArea.getCentreY() })); }
        g.setColour(juce::Colour(0xfff06e6e));
        g.drawText(t, updateArea.withTrimmedLeft(14), juce::Justification::centredLeft, false);
    }
    in.removeFromRight(16);
    const juce::String version = "V " MARK_VERSION_STRING " - developed with AI assistance";
    const int vw = juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f), version) + 2;
    g.setColour(p.mu);
    g.drawText(version, in.removeFromLeft(vw), juce::Justification::centredLeft, false);
    in.removeFromLeft(16);
    g.setColour(p.ink);
    g.drawText(flash.isNotEmpty() ? flash : (hint.isNotEmpty() ? hint : juce::String(kDefaultHint)), in, juce::Justification::centredLeft, true);
}

void MainComponent::drawStart(juce::Graphics& g) {
    const auto& p = pal();
    auto body = getLocalBounds().withTrimmedTop(48).withTrimmedBottom(30).reduced(10);
    auto card = body.withSizeKeepingCentre(std::min(620, body.getWidth() - 40), 330);
    drawPanel(g, card.toFloat(), p.pn);
    auto drop = card.reduced(18).withHeight(222).toFloat();
    juce::Path dash; dash.addRoundedRectangle(drop, 10.0f);
    juce::Path dashed; const float d[] = { 6.0f, 5.0f };
    juce::PathStrokeType(1.5f).createDashedStroke(dashed, dash, d, 2);
    g.setColour(dropHover ? p.accent : p.ln); g.fillPath(dashed);
    // the icon also switches the look (System / Dark / Light), like the one in the header
    startIconArea = juce::Rectangle<float>(48, 48).withCentre({ drop.getCentreX(), drop.getY() + 46 }).toNearestInt();
    if (icon) icon->drawWithin(g, startIconArea.toFloat(), juce::RectanglePlacement::centred, 1.0f);
    g.setFont(uiFont(10.5f)); g.setColour(p.mu);
    g.drawText(juce::String("Look: ") + (themeMode == ThemeMode::System ? "System" : themeMode == ThemeMode::Dark ? "Dark" : "Light") + " (click the icon)",
               drop.withY((float)startIconArea.getBottom() + 4.0f).withHeight(14.0f), juce::Justification::centred, false);
    g.setFont(uiFont(17.0f, true)); g.setColour(p.ink);
    g.drawText("Drop student files or a folder here", drop.withY(drop.getY() + 96).withHeight(26), juce::Justification::centred, false);
    g.setFont(uiFont(12.5f)); g.setColour(p.mu);
    g.drawText("WAV, AIFF, FLAC, MP3 or M4A · a folder brings all files in it, also in sub-folders (batch)"_u, drop.withY(drop.getY() + 124).withHeight(20), juce::Justification::centred, true);
    auto row = juce::Rectangle<int>(card.getX() + 24, card.getBottom() - 52, 120, 30);
    g.setFont(uiFont(12.5f, true)); g.setColour(p.ink);
    g.drawText("Exercise preset", row, juce::Justification::centredLeft, false);
    if (lib.size() > 0) {
        g.setFont(uiFont(12.0f)); g.setColour(p.mu);
        g.drawText(juce::String(lib.size()) + (lib.size() == 1 ? " file" : " files") + " in this session · Review shows them"_u,
                   card.withY(card.getBottom() + 12).withHeight(20), juce::Justification::centred, false);
    }
}

void MainComponent::drawFinish(juce::Graphics& g) {
    const auto& p = pal();
    auto body = getLocalBounds().withTrimmedTop(48).withTrimmedBottom(30).reduced(10).reduced(20, 10);
    auto card = body.removeFromTop(136);
    drawPanel(g, card.toFloat(), p.pn);
    auto in = card.reduced(20, 16);
    g.setFont(uiFont(15.0f, true)); g.setColour(p.ink);
    Item* it = cur();
    g.drawText(it ? "Markers for REAPER · "_u + it->file.getFileName() : juce::String("Markers for REAPER"), in.removeFromTop(24), juce::Justification::centredLeft, true);
    g.setFont(uiFont(12.5f)); g.setColour(p.mu);
    g.drawFittedText("Saves the markers of the selected file (ignored ones are left out) as a CSV. In REAPER: View > Region/Marker Manager > Import. "
                     "Feedback sheets and the Moodle export follow in the next builds.", in.removeFromTop(44), juce::Justification::topLeft, 2, 1.0f);

    body.removeFromTop(14);
    // batch overview: every file of the session
    auto list = body;
    const auto listPanel = body;
    drawPanel(g, list.toFloat(), p.pn);
    {
        juce::Graphics::ScopedSaveState s(g);
        juce::Path clip; clip.addRoundedRectangle(list.toFloat(), 10.0f); g.reduceClipRegion(clip);
        int ready = 0, ok = 0, notes = 0, fix = 0;
        for (int i = 0; i < lib.size(); ++i) if (lib.at(i).state == Item::State::Ready) {
            ++ready;
            if (lib.at(i).verdict == Verdict::Approved) ++ok; else if (lib.at(i).verdict == Verdict::ApprovedWithNotes) ++notes; else ++fix;
        }
        drawPanelTitle(g, list.removeFromTop(34), "Batch overview", ready == 0 ? juce::String() : juce::String(ok) + " approved · "_u + juce::String(notes) + " with notes · "_u + juce::String(fix) + " to correct");
        auto head = list.removeFromTop(26).reduced(12, 0);
        g.setFont(uiFont(11.0f, true)); g.setColour(p.mu);
        const int cw = std::max(200, head.getWidth() - 3 * 110 - 170);
        auto col = [&](juce::Rectangle<int>& r, int w) { return r.removeFromLeft(w); };
        { auto h = head; g.drawText("File", col(h, cw), juce::Justification::centredLeft, false); g.drawText("Integrated", col(h, 110), juce::Justification::centredRight, false);
          g.drawText("True peak", col(h, 110), juce::Justification::centredRight, false); g.drawText("Markers", col(h, 110), juce::Justification::centredRight, false);
          g.drawText("QC", h, juce::Justification::centredRight, false); }
        for (int i = 0; i < lib.size(); ++i) {
            auto row = list.removeFromTop(30);
            if (row.getBottom() > list.getBottom() + 30) break;
            g.setColour(i == lib.selected() ? p.sel : (i % 2 ? p.zeb : p.pn)); g.fillRect(row);
            const juce::Colour ink = i == lib.selected() ? p.selInk : p.ink;
            auto r = row.reduced(12, 0);
            Item& x = lib.at(i);
            g.setFont(uiFont(12.5f)); g.setColour(ink);
            g.drawText(x.file.getFileName(), col(r, cw), juce::Justification::centredLeft, true);
            g.setFont(monoFont(11.5f, false));
            if (x.state == Item::State::Ready) {
                int act = 0; for (auto& m : x.markers) if (!m.ignored) ++act;
                g.drawText(x.report.integratedLufs > -900 ? juce::String(x.report.integratedLufs, 1) + " LUFS" : juce::String("-"), col(r, 110), juce::Justification::centredRight, false);
                g.drawText(x.report.truePeakDbtp > -900 ? juce::String(x.report.truePeakDbtp, 1) + " dBTP" : juce::String("-"), col(r, 110), juce::Justification::centredRight, false);
                g.drawText(juce::String(act), col(r, 110), juce::Justification::centredRight, false);
                const juce::String v = verdictText(x.verdict);
                const float pw = (float)juce::GlyphArrangement::getStringWidthInt(uiFont(10.5f, true), v) + 22.0f;
                drawChip(g, r.toFloat().removeFromRight(pw).withSizeKeepingCentre(pw, 18.0f), v, verdictColour(x.verdict));
            } else {
                g.setColour(i == lib.selected() ? p.selInk : p.mu);
                g.drawText(x.state == Item::State::Failed ? x.error : juce::String("Analysing ..."), r, juce::Justification::centredRight, true);
            }
        }
        if (lib.size() == 0) {
            g.setFont(uiFont(12.5f)); g.setColour(p.mu);
            g.drawText("No files yet. Start: drop the files of an exercise.", list.removeFromTop(40).reduced(12, 0), juce::Justification::centredLeft, false);
        }
    }
    drawPanelOutline(g, listPanel);
}

} // namespace mark
