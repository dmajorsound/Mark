#include "MainComponent.h"
#include "Lang.h"
#include "SheetEditor.h"
#include "MarkData.h"
#include "../speech/Speech.h"
#include "Texts.h"

#ifndef MARK_VERSION_STRING
 #define MARK_VERSION_STRING "0.0.0"
#endif

namespace mark {

static const char* kDefaultHint = N("Point at any control to see what it does. Press ? for all shortcuts.");

// ---------------------------------------------------------------------------------------------------------------------
// Shortcuts overlay ("?")
namespace {
struct ShortcutsOverlay : juce::Component {
    std::function<void()> onClose;
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        g.fillAll(juce::Colours::black.withAlpha(0.45f));
        auto card = getLocalBounds().withSizeKeepingCentre(std::min(1240, getWidth() - 40), std::min(560, getHeight() - 40));
        drawPanel(g, card.toFloat(), p.pn);
        auto in = card.reduced(24, 18);
        g.setFont(uiFont(16.0f, true)); g.setColour(p.ink);
        g.drawText(T("Keyboard shortcuts"), in.removeFromTop(28), juce::Justification::centredLeft, false);
        g.setFont(uiFont(11.5f)); g.setColour(p.mu);
        g.drawText(T("Click anywhere or press Esc to close"), in.removeFromTop(18), juce::Justification::centredLeft, false);
        in.removeFromTop(10);
#if JUCE_MAC
        const juce::String cmd = "Cmd", opt = "Option";   // i18n: no (key names)
#else
        const juce::String cmd = "Ctrl", opt = "Alt";   // i18n: no (key names)
#endif
        // three columns: playing and looking, markers and listening, grading and files; short texts, nothing cut off
        const std::vector<std::pair<juce::String, juce::String>> play = {
            { T("Space"), T("Play / stop") }, { T("Shift Space"), T("Play from the start") }, { "W", T("To the start of the file") }, { T("Home / End"), T("Playhead to start / end") },
            { T("T  or  +"), T("Zoom in (time)") }, { T("R  or  -"), T("Zoom out (time)") }, { opt + " +  /  " + opt + " -", T("Zoom the height") },
            { T("Shift 1 / 2"), T("Wave view / X-ray view") }, { opt + " ]  /  " + opt + " [", T("Next / previous colour preset") },
            { "S", T("Stereo downmix (headphones)") }, { T("Ctrl 9"), T("Picture window") }, { T("Ctrl 0"), T("Focus: waveform, markers, grading") }, { "Z", T("Zoom the panel under the mouse") } };
        const std::vector<std::pair<juce::String, juce::String>> mark = {
            { "L", T("Play the problem spots") }, { T("Comma / Period"), T("Previous / next marker") },
            { "M", T("Marker at the playhead") }, { T("Tab"), T("Writing a marker: on to the next") }, { "E", T("Edit the marker text") }, { "I", T("Ignore / use the marker") },
            { opt + T(" click"), T("Delete a marker (automatic: ignore)") }, { T("Delete"), T("Marker away · in the file list: files off") },
            { "N", T("Voice note at the marker") }, { "D", T("Dictate the feedback text") }, { T("A  /  Shift A"), T("Reference mix (same loudness) / choose it") }, { "V / P", T("REAPER: volume / pan envelopes") }, { "?", T("This list") } };
        const std::vector<std::pair<juce::String, juce::String>> grading = {
            { opt + " 1 / 2 / 3", T("QC: approved / notes / correction") }, { "0 - 9", T("Points (Return: next file)") }, { T("Shift Down"), T("Next file to review") },
            { T("Up / Down"), T("Previous / next file") }, { cmd + " 1 / 2 / 3", T("Start / Review / Finish") },
            { cmd + " O", T("Open files") }, { cmd + " E", T("Export REAPER markers") }, { cmd + " C", T("Copy the findings as text") },
            { cmd + " +  /  " + cmd + " -", T("Interface size") }, { T("Right-click file"), T("Export, rename, remove") } };
        const int colW = (in.getWidth() - 40) / 3;
        auto drawCol = [&](juce::Rectangle<int> col, const std::vector<std::pair<juce::String, juce::String>>& rows) {
            for (const auto& r : rows) {
                auto row = col.removeFromTop(36);
                auto key = row.removeFromLeft(128).withSizeKeepingCentre(128, 26);
                const int kw = juce::GlyphArrangement::getStringWidthInt(monoFont(11.0f), r.first) + 14;
                auto cap = key.withWidth(std::min(128, kw)).toFloat();
                g.setColour(p.btn); g.fillRoundedRectangle(cap, 6.0f);
                g.setColour(p.ln); g.drawRoundedRectangle(cap.reduced(0.5f), 6.0f, 1.0f);
                g.setFont(monoFont(11.0f)); g.setColour(p.ink);
                g.drawText(r.first, cap, juce::Justification::centred, false);
                g.setFont(uiFont(12.0f)); g.setColour(p.ink);
                g.drawFittedText(r.second, row.withTrimmedLeft(8), juce::Justification::centredLeft, 2, 0.9f);
            }
        };
        drawCol(in.removeFromLeft(colW), play); in.removeFromLeft(20);
        drawCol(in.removeFromLeft(colW), mark); in.removeFromLeft(20);
        drawCol(in, grading);
    }
    void mouseUp(const juce::MouseEvent&) override { if (onClose) onClose(); }
};
}

// ---------------------------------------------------------------------------------------------------------------------
MainComponent::MainComponent(bool withAudioDevice) : player(withAudioDevice), realWindow(withAudioDevice) {
    juce::PropertiesFile::Options o;
    o.applicationName = "MARK"; o.folderName = "dmajorsound"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";   // i18n: no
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
#if JUCE_MAC
    setup(tabStart, "Start · drop the files of an exercise, choose the preset. Cmd 1"_u);
    setup(tabReview, "Review · listen, mark and check. Cmd 2"_u);
    setup(tabFinish, "Finish · export markers and reports, copy the findings. Cmd 3"_u);
#else
    setup(tabStart, "Start · drop the files of an exercise, choose the preset. Ctrl 1"_u);
    setup(tabReview, "Review · listen, mark and check. Ctrl 2"_u);
    setup(tabFinish, "Finish · export markers and reports, copy the findings. Ctrl 3"_u);
#endif
    tabStart.setConnectedEdges(juce::Button::ConnectedOnRight);
    tabReview.setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    tabFinish.setConnectedEdges(juce::Button::ConnectedOnLeft);
    tabStart.onClick = [this] { showPage(Page::Start); };
    tabReview.onClick = [this] { showPage(Page::Review); };
    tabFinish.onClick = [this] { showPage(Page::Finish); };
#if JUCE_MAC
    setup(viewWave, "Wave view · waveform and loudness curve. Shift 1"_u);
    setup(viewXray, "X-ray view · spectrogram like an X-ray film. Shift 2, colour presets Option ] / ["_u);
#else
    setup(viewWave, "Wave view · waveform and loudness curve. Shift 1"_u);
    setup(viewXray, "X-ray view · spectrogram like an X-ray film. Shift 2, colour presets Alt ] / ["_u);
#endif
    viewWave.setConnectedEdges(juce::Button::ConnectedOnRight);
    viewXray.setConnectedEdges(juce::Button::ConnectedOnLeft);
    viewWave.onClick = [this] { view.setMode(Viewer::Mode::Wave); saveSettings(); refreshAll(); };
    viewXray.onClick = [this] { view.setMode(Viewer::Mode::Xray); saveSettings(); refreshAll(); };
    setup(renameBtn, "Rename the loaded files before the analysis: cut, replace, Moodle's name off, numbers, name schema"_u);
    renameBtn.onClick = [this] { showRename({}); };
    setup(resumeBtn, "Load the files of the last session again (reviews, markers and points are kept with each file)");
    resumeBtn.onClick = [this] { resumeSession(); };
    // the grading folders (one exercise in a folder of its own)
    setup(folioContinueBtn, "Open the grading folder you worked on last: its files, criteria and reviews");
    folioContinueBtn.onClick = [this] { const auto r = recentFolios(); if (!r.isEmpty()) openFolio(juce::File(r[0])); };
    setup(folioMoreBtn, "The other grading folders you worked on");
    folioMoreBtn.onClick = [this] {
        juce::PopupMenu m;
        const auto r = recentFolios();
        for (int i = 1; i < r.size(); ++i) m.addItem(i, juce::File(r[i]).getFileName());
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&folioMoreBtn), [this, r](int c) { if (c > 0 && c < r.size()) openFolio(juce::File(r[c])); });
    };
    setup(folioNewBtn, "A new grading folder for this exercise: a name and a place. The files in the list and the settings of the Start page come along");
    folioNewBtn.onClick = [this] { newFolio(); };
    setup(folioOpenBtn, "Open a grading folder (also one from another computer or a USB stick)");
    folioOpenBtn.onClick = [this] { chooseFolio(); };
    setup(stereoBtn, "Headphones: hear 5.1 / 7.1 / Dolby E as the ITU stereo downmix (centre and surrounds -3 dB, no LFE). S"_u);
    stereoBtn.setClickingTogglesState(true);
    stereoBtn.onClick = [this] { player.setStereoDownmix(stereoBtn.getToggleState()); saveSettings(); };
    // the listening level: what is heard, never the files or the meters
    monitor.setSliderStyle(juce::Slider::LinearHorizontal);
    monitor.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    monitor.setRange(-60.0, 12.0, 0.5);
    monitor.setSkewFactorFromMidPoint(-12.0);
    monitor.setDoubleClickReturnValue(true, 0.0);
    monitor.setValue(0.0, juce::dontSendNotification);
    monitor.getProperties().set("hint", "Listening level: only what you hear, not the files or the meters. Alt+click (or double-click): back to 0 dB"_u);
    monitor.onValueChange = [this] { applyMonitor(); saveSettings(); };
    addChildComponent(monitor);
    for (auto* b : { &dim1, &dim2 }) {
        b->setClickingTogglesState(true);
        b->onClick = [this, b] { if (b->getToggleState()) (b == &dim1 ? dim2 : dim1).setToggleState(false, juce::dontSendNotification); applyMonitor(); };
        addChildComponent(*b);
    }
    dim1.getProperties().set("hint", "Dim 1: listen 10 dB lower (click again: back)");
    dim2.getProperties().set("hint", "Dim 2: listen 20 dB lower (click again: back)");
    setup(focusBtn, "Focus: only the waveform, the markers and the grading. Meters, scopes and the REAPER project hide. Ctrl 0"_u);
    focusBtn.setClickingTogglesState(true);
    focusBtn.onClick = [this] { setFocus(focusBtn.getToggleState()); };
    setup(pictureBtn, "Picture reference · a video, or clips on a reel, in sync with the playhead. Ctrl 9"_u);
    pictureBtn.onClick = [this] { showPicture(!(pictureWin && pictureWin->isVisible())); };
    setup(help, "Help · all keyboard shortcuts. Press ?"_u);
    help.onClick = [this] { showShortcuts(true); };

    setup(prevFile, "Previous file · Up arrow"_u);
    setup(nextFile, "Next file · Down arrow"_u);
    prevFile.getProperties().set("icon", "prevfile");
    nextFile.getProperties().set("icon", "nextfile");
    prevFile.onClick = [this] { stepFile(-1); };
    nextFile.onClick = [this] { stepFile(1); };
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
    // the problem spots: in the marker panel's title row (it plays the markers the list shows)
    tourBtn.getProperties().set("hint", "Play the problem spots one after the other: 2 s before each marker to 3 s after it (the markers the list shows). L; again: stop"_u);
    tourBtn.setWantsKeyboardFocus(false);
    tourBtn.setClickingTogglesState(false);
    markers.addChildComponent(tourBtn);
    markers.titleButton = &tourBtn;
    tourBtn.onClick = [this] { if (tourAt >= 0) stopTour(true); else startTour(); };
    ignore.onClick = [this] { toggleIgnore(); };

    setup(chooseBtn, "Choose the files or the folder of the exercise · several at once is fine"_u);
    chooseBtn.getProperties().set("primary", true);
    chooseBtn.onClick = [this] { chooseFiles(); };
    setup(exportBtn, "Saves the markers of the selected file as a CSV for REAPER (Region/Marker Manager, Import)");
    exportBtn.onClick = [this] { exportMarkers(); };
    setup(reportBtn, "Saves the QC report of the selected files as a web page (opens in any browser, prints to PDF)");
    reportBtn.onClick = [this] { exportSelection(ExportWhat::Report); };
    setup(moodleBtn, "Writes Moodle's grading worksheet (grades and comments) and a ZIP with every student's feedback sheet and markers");
    moodleBtn.getProperties().set("primary", true);
    moodleBtn.onClick = [this] { exportMoodle(); };
    setup(sheetsBtn, "Saves the feedback sheets of the selected students as web pages (without Moodle)");
    sheetsBtn.onClick = [this] { exportFeedbackSheets(); };
    setup(qcListBtn, "Saves a QC list (CSV) of the selected files: every finding with timecode in and out, status and note");
    qcListBtn.onClick = [this] { exportSelection(ExportWhat::QcList); };
    setup(modeTeach, "Teaching: student submissions, grades, Moodle and feedback sheets");
    setup(modeStudio, "Studio QC: masters, flags with timecode, markers and QC list as CSV; no grades");
    modeTeach.setConnectedEdges(juce::Button::ConnectedOnRight);
    modeStudio.setConnectedEdges(juce::Button::ConnectedOnLeft);
    modeTeach.onClick = [this] { setStudioMode(false); };
    modeStudio.onClick = [this] { setStudioMode(true); };
    setup(copyBtn, "Copies the findings and markers of the selected file as text");
    copyBtn.onClick = [this] { copyFindings(); };
    setup(selectAllBtn, "Select every file for the exports (or click files in the list, Cmd / Shift click for several)"_u);
    selectAllBtn.onClick = [this] { std::vector<int> all; for (int i = 0; i < lib.size(); ++i) all.push_back(i); work.selectRows(all); repaint(); };

    fillPresetCombo(startPreset, lib.presets(), true);   // built-in names in MARK's language, grouped by folder
    startPreset.setSelectedId(lib.presetIndex() + 1, juce::dontSendNotification);
    startPreset.onChange = [this] { lib.setPreset(startPreset.getSelectedId() - 1); saveSettings(); };
    startPreset.getProperties().set("hint", "Exercise preset · the delivery rules every file is checked against"_u);
    addChildComponent(startPreset);   // (the Start page uses the quick setup below the drop zone)
    quickSetup.onChanged = [this] { saveSettings(); refreshAll(); resized(); repaint(); if (criteriaWin && criteriaWin->isVisible()) criteriaWin->reload(); };
    quickSetup.onCriteria = [this] { openCriteria(); };
    addChildComponent(quickSetup);

    timeDisplay.text = [this] { return juce::String(formatTimecode(player.position() + (cur() ? cur()->tcStart : 0.0), fps)); };
    timeDisplay.getProperties().set("hint", "Playhead · timecode at 25 fps"_u);
    addAndMakeVisible(timeDisplay);
    addAndMakeVisible(view);
    addAndMakeVisible(meters);
    meters.getProperties().set("hint", "Peak level at the playhead (dBFS) with peak hold · the number is the highest peak · red light: clipped · click to reset"_u);
    view.getProperties().set("hint", "Viewer · click to set the playhead, drag a hand-set marker to move it, Cmd + wheel zooms"_u);
    view.setFps(fps);
    addAndMakeVisible(work);
    findings.embedded = true;
    right.addAndMakeVisible(findings);
    right.addChildComponent(grade);
    for (auto* b : { &right.tabF, &right.tabG }) { b->setWantsKeyboardFocus(false); right.addAndMakeVisible(*b); }
    right.tabF.setConnectedEdges(juce::Button::ConnectedOnRight);
    right.tabG.setConnectedEdges(juce::Button::ConnectedOnLeft);
    right.tabF.getProperties().set("hint", "Findings · the machine checks. Key F"_u);
    right.tabG.getProperties().set("hint", "Grade · QC, points, late days and your feedback text. Key G"_u);
    right.tabF.onClick = [this] { showSideTab(0); };
    right.tabG.onClick = [this] { showSideTab(1); };
    addAndMakeVisible(right);
    grade.feedbackLanguage = [this] { return feedbackLang; };
    grade.onEditPhrases = [this] { openSettings(5); };   // Settings > Texts
    grade.onPointsDone = [this] { nextToReview(); };      // Return in a points field
    grade.onDictate = [this] { toggleDictation(); };
    grade.onChanged = [this] { work.refresh(); findings.refresh(); right.repaint(); view.repaint(); };
    addAndMakeVisible(markers);
    markers.fps = fps;

    lib.onChange = [this] { refreshAll(); };
    work.onSelect = [this](int i) { selectFile(i); };
    work.onContextMenu = [this](int row) { fileMenu(row); };
    for (auto* d : { &workDivider, &findDivider }) { d->getProperties().set("hint", "Drag to make the column wider or narrower"); addAndMakeVisible(*d); }
    workDivider.onDrag = [this](int dx) { if (dragStartW == 0) dragStartW = workW; workW = dragStartW + dx; resized(); };
    findDivider.onDrag = [this](int dx) { if (dragStartW == 0) dragStartW = findW; findW = dragStartW - dx; resized(); };
    workDivider.onEnd = findDivider.onEnd = [this] { dragStartW = 0; saveSettings(); };
    // the marker list: drag the bar above it to make it taller or lower (the viewer takes the rest)
    markerDivider.getProperties().set("hint", "Drag to make the marker list taller or lower");
    addAndMakeVisible(markerDivider);
    markerDivider.onDrag = [this](int dy) { if (dragStartW == 0) dragStartW = markers.getHeight(); markersH = juce::jlimit(90, 800, dragStartW - dy); resized(); };
    markerDivider.onEnd = [this] { dragStartW = 0; saveSettings(); };
    // the REAPER project under the player: same time axis and playhead as the viewer; the sound stays the file's
    project.getTime = [this] { return player.position(); };
    project.getVisibleStart = [this] { return view.visibleStart(); };
    project.getVisibleLength = [this] { return view.visibleLength(); };
    project.getTimeAxis = [this] { const auto a = view.timeAxisX(); const float dx = (float)(view.getX() - project.getX()); return juce::Range<float>(a.getStart() + dx, a.getEnd() + dx); };
    project.onSeek = [this](double t) { seek(t); };
    meters.onScopeToggled = [this](bool) { saveSettings(); resized(); };
    project.onChanged = [this] { if (Item* it = cur()) lib.reviewChanged(*it); };
    project.onClose = [this] { if (Item* it = cur()) { lib.detachRpp(*it); refreshAll(); resized(); } };
    addChildComponent(project);
    projectDivider.getProperties().set("hint", "Drag to make the REAPER project taller or lower");
    addChildComponent(projectDivider);
    projectDivider.onDrag = [this](int dy) { if (dragStartW == 0) dragStartW = project.getHeight(); projectH = juce::jlimit(90, 600, dragStartW - dy); resized(); };
    projectDivider.onEnd = [this] { dragStartW = 0; saveSettings(); };
    // the meter column: drag its edge to make it wider or narrower (double-click: back to its own width)
    meterDivider.getProperties().set("hint", "Drag to make the meters wider or narrower");
    addChildComponent(meterDivider);
    meterDivider.onDrag = [this](int dx) { if (dragStartW == 0) dragStartW = meters.getWidth(); metersW = juce::jlimit(90, 520, dragStartW + dx); resized(); };
    meterDivider.onEnd = [this] { dragStartW = 0; saveSettings(); };
    // fold and zoom for every panel; the folded strips
    static const char* stripNames[kPanels] = { N("Files"), N("Meters"), "", N("REAPER project"), N("Markers"), N("Findings") };   // i18n: no (the "" is the waveform)
    for (int i = 0; i < kPanels; ++i) {
        strips[i].title = stripNames[i][0] ? T(stripNames[i]) : juce::String();
        strips[i].upright = i == pWork || i == pRight || i == pMeters;
        strips[i].onOpen = [this, i] { toggleCollapsed(i); };
        strips[i].getProperties().set("hint", T("Folded: click to open it again"));
        addChildComponent(strips[i]);
        tools[i].onFold = [this, i] { toggleCollapsed(i); };
        tools[i].onZoom = [this, i] { toggleZoom(i); };
        tools[i].getProperties().set("hint", T("Fold this panel away (left) or zoom it over the window (right, or Z with the mouse over it)"));
        addChildComponent(tools[i]);
    }
    findings.onPreset = [this](int i) { lib.setPreset(i); saveSettings(); };
    findings.onProgramme = [this](int p) { lib.setDolbyProgramme(lib.selected(), p); };
    findings.onCommentForAll = [this](const std::string& id) { commentForAll(id); };
    // the sync check measures against the preset's reference mix (Shift A), when there is one
    lib.referenceFile = [this] {
        if (lib.presetIndex() < 0 || lib.presets().empty()) return juce::File();
        const juce::String path = settings.getUserSettings()->getValue("reference." + juce::String::fromUTF8(lib.presets()[(size_t)lib.presetIndex()].name.c_str()));   // i18n: no
        return path.isNotEmpty() ? juce::File(path) : juce::File();
    };
    findings.onByHand = [this](const std::string& id, bool set, Status s) { if (Item* it = cur()) { lib.setCheckByHand(*it, id, set, s); refreshAll(); } };
    findings.onIgnore = [this](const std::string& id, bool ignore) {
        if (Item* it = cur()) { lib.setCheckIgnored(*it, id, ignore); markers.refresh(); view.repaint(); refreshAll(); }
    };
    findings.onJumpToMarker = [this](int id) {
        if (auto* it = cur()) for (auto& m : it->markers) if (m.id == id) { seek(m.time); view.setSelectedMarker(id); markers.select(id); }
    };
    markers.onFilter = [this](int k) { view.setMarkerFilter(k); };
    markers.onSelect = [this](int id) {
        view.setSelectedMarker(id);
        // the playhead goes there at once, also while playing (playback goes on from the marker)
        if (auto* it = cur()) for (auto& m : it->markers) if (m.id == id) seek(m.time);
    };
    markers.onChanged = [this] { if (auto* it = cur()) lib.reviewChanged(*it); view.repaint(); grabKeyboardFocus(); };
    view.onSeek = [this](double t) { seek(t); };
    view.onDeleteMarker = [this](int id) { deleteMarker(id); };
    view.onSplitChanged = [this](float) { saveSettings(); };
    markers.onDelete = [this](int id) { deleteMarker(id); };
    view.onSelectMarker = [this](int id) {   // a marker clicked in the view: select it and jump there (also while playing)
        markers.select(id);
        if (auto* it = cur()) for (auto& m : it->markers) if (m.id == id) seek(m.time);
    };
    view.onMoveMarker = [this](int id, double t) {
        if (auto* it = cur()) for (auto& m : it->markers) if (m.id == id) { const double len = m.end > m.time ? m.end - m.time : 0.0; m.time = t; if (len > 0) m.end = t + len; }
        if (auto* it = cur()) lib.reviewChanged(*it);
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
    if (withAudioDevice) {
        appleExtras.addItem(60, T("Settings ..."));
        juce::MenuBarModel::setMacMainMenu(this, &appleExtras);
    }
#endif
    showSideTab(0);
    setSize(1280, 840);
    if (realWindow && std::abs(uiScale - 1.0f) > 0.01f) { const float f = uiScale; uiScale = 1.0f; juce::MessageManager::callAsync([sp = juce::Component::SafePointer<MainComponent>(this), f] { if (sp) sp->setUiScale(f); }); }
    // the last session (after a crash, or simply the work of yesterday): offered on the Start page
    {
        const juce::var ls = juce::JSON::parse(sessionFile().loadFileAsString());
        int n = 0;
        if (auto* fa = ls["files"].getArray()) for (auto& f : *fa) if (juce::File(f.toString()).existsAsFile()) ++n;
        if (n > 0) {
            lastSession = ls;
            const juce::Time t = juce::Time::fromISO8601(ls["saved"].toString());
            resumeBtn.setButtonText(TF(n == 1 ? "Resume the last session · {1} file · {2}" : "Resume the last session · {1} files · {2}", n,
                                       t.toMilliseconds() > 0 ? t.formatted("%d.%m. %H:%M") : juce::String()));   // i18n: no (date format)
        }
    }
    showPage(Page::Start);
    startTimerHz(30);
}

MainComponent::~MainComponent() {
#if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu(nullptr);
#endif
    juce::Desktop::getInstance().removeDarkModeSettingListener(this);
    if (noteDm) { noteDm->removeAudioCallback(&notePlayer); noteDm->closeAudioDevice(); }   // before the note player goes
    rec.stop();
    removeMouseListener(this);
    saveSettings();
    lib.saveDirtyReviews();
    setLookAndFeel(nullptr);
}

// ---------------------------------------------------------------------------------------------------------------------
void MainComponent::loadSettings() {
    auto* s = settings.getUserSettings();
    const int tm = s->getIntValue("theme", 0);
    themeMode = tm == 1 ? ThemeMode::Dark : tm == 2 ? ThemeMode::Light : ThemeMode::System;
    lib.setPreset(juce::jlimit(0, (int)lib.presets().size() - 1, s->getIntValue("preset", 0)));
    view.setMode(s->getIntValue("view", 1) == 0 ? Viewer::Mode::Wave : Viewer::Mode::Xray);
    stereoBtn.setToggleState(s->getBoolValue("stereoDownmix", false), juce::dontSendNotification);
    focusBtn.setToggleState(s->getBoolValue("focus", false), juce::dontSendNotification);
    { const int mask = s->getIntValue("foldedPanels", 0); for (int i = 0; i < kPanels; ++i) collapsed[i] = (mask >> i) & 1 && i != pView; }
    metersW = s->getIntValue("metersW", 0);
    view.setWaveShare((float)s->getDoubleValue("waveShare", -1.0));
    pictureSnap = s->getIntValue("pictureSnap", 1);   // clip snap in the picture window: frames by default
    if (const auto sp = s->getValue("sharedPicture"); sp.isNotEmpty()) lib.sharedReel = Reel::fromVar(juce::JSON::parse(sp));
    player.setStereoDownmix(stereoBtn.getToggleState());
    monitor.setValue(juce::jlimit(-60.0, 12.0, s->getDoubleValue("monitorDb", 0.0)), juce::dontSendNotification);
    player.setMonitor(monitor.getValue(), 0.0);
    view.setColormap(s->getIntValue("colormap", 0));
    workW = s->getIntValue("workW", 236);
    uiScale = (float)s->getDoubleValue("uiScale", 1.0);
    feedbackLang = german() ? "de" : "en";   // the feedback sheet and the spell check follow MARK's language
    teacher = s->getValue("teacher");
    studio = s->getValue("mode") == "studio";
    lib.studioMode = studio;
    view.studio = studio;
    lib.setDefaultTcStart(s->getDoubleValue("defaultTc", 0.0));
    course = s->getValue("course");
    fps = s->getDoubleValue("fps", 25.0);
    {
        std::vector<Preset> ps;
        if (loadPresets(ps)) {
            // 0.5.2: points are the standard (5 points, passed from 3). Presets saved before switch over once
            if (!s->getBoolValue("pointsStandard", false)) {
                for (auto& p : ps) { p.grading.mode = Grading::Mode::Points; p.grading.pointsMax = 5.0; p.grading.passPoints = 3.0; p.grading.pointsRounding = 0.5; }
                savePresets(ps);
            }
            lib.setPresets(ps, juce::jlimit(0, (int)ps.size() - 1, s->getIntValue("preset", 0)));
        }
        s->setValue("pointsStandard", true);
        // every start begins with the quick selection: no exercise preset is loaded by itself
        lib.setPreset(lib.quickIndex());
        const juce::var sc = juce::JSON::parse(s->getValue("gradeScale"));
        if (sc.isObject()) lib.setScale(scaleFromVar(sc));
    }
    findW = s->getIntValue("findW", 318);
    markersH = s->getIntValue("markersH", 200);
    projectH = s->getIntValue("projectH", 170);
    meters.setScopeShown(s->getBoolValue("scope", true));
}

void MainComponent::saveSettings() {
    auto* s = settings.getUserSettings();
    s->setValue("theme", themeMode == ThemeMode::Dark ? 1 : themeMode == ThemeMode::Light ? 2 : 0);
    s->setValue("preset", lib.presetIndex());
    s->setValue("view", view.getMode() == Viewer::Mode::Wave ? 0 : 1);
    s->setValue("colormap", view.getColormap());
    s->setValue("workW", workW);
    s->setValue("uiScale", uiScale);
    s->setValue("language", german() ? "de" : "en");
    s->setValue("teacher", teacher);
    s->setValue("mode", studio ? "studio" : "teaching");
    s->setValue("stereoDownmix", stereoBtn.getToggleState());
    s->setValue("monitorDb", monitor.getValue());
    s->setValue("focus", focusBtn.getToggleState());
    { int mask = 0; for (int i = 0; i < kPanels; ++i) if (collapsed[i]) mask |= 1 << i; s->setValue("foldedPanels", mask); }
    s->setValue("metersW", metersW);
    s->setValue("waveShare", view.getWaveShare());
    s->setValue("pictureSnap", pictureSnap);
    s->setValue("sharedPicture", lib.sharedReel ? juce::JSON::toString(lib.sharedReel->toVar(), true) : juce::String());
    s->setValue("defaultTc", lib.defaultTcStart());
    s->setValue("course", course);
    s->setValue("fps", fps);
    s->setValue("gradeScale", juce::JSON::toString(scaleToVar(lib.scale()), true));
    s->setValue("findW", findW);
    s->setValue("markersH", markersH);
    s->setValue("projectH", projectH);
    s->setValue("scope", meters.scopeShown());
    s->saveIfNeeded();
}

void MainComponent::setThemeMode(ThemeMode m) { themeMode = m; saveSettings(); applyTheme(); }

void MainComponent::applyTheme() {
    const bool dark = themeMode == ThemeMode::Dark || (themeMode == ThemeMode::System && juce::Desktop::getInstance().isDarkModeActive());
    setDarkPalette(dark);
    lnf.refresh();
    juce::LookAndFeel::setDefaultLookAndFeel(&lnf);
    sendLookAndFeelChange();
    recolourTextEditors(*this);
    if (criteriaWin) { criteriaWin->setBackgroundColour(pal().pn); criteriaWin->sendLookAndFeelChange(); recolourTextEditors(*criteriaWin); criteriaWin->repaint(); }
    if (settingsWin) { settingsWin->setBackgroundColour(pal().pn); settingsWin->sendLookAndFeelChange(); recolourTextEditors(*settingsWin); settingsWin->repaint(); }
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
    project.setItem(it, fps);
    if (project.isVisible() != showsProject()) resized();   // the project panel comes or goes with the file
    view.setTarget(lib.presets()[(size_t)lib.presetIndex()].targetLufs);
    view.setInactive(lib.presets()[(size_t)lib.presetIndex()].disabledChecks);
    work.refresh();
    findings.refresh();
    grade.refresh();
    updateRightNote();
    markers.refresh();
    updatePicture();
    startPreset.setSelectedId(lib.presetIndex() + 1, juce::dontSendNotification);
    viewWave.setToggleState(view.getMode() == Viewer::Mode::Wave, juce::dontSendNotification);
    viewXray.setToggleState(view.getMode() == Viewer::Mode::Xray, juce::dontSendNotification);
    const bool have = it && it->state == Item::State::Ready;
    exportBtn.setEnabled(have);
    qcListBtn.setEnabled(have);
    modeTeach.setToggleState(!studio, juce::dontSendNotification);
    modeStudio.setToggleState(studio, juce::dontSendNotification);
    sheetsBtn.setEnabled(have);
    {
        bool any = false;
        for (int i = 0; i < lib.size(); ++i) if (lib.at(i).state == Item::State::Ready) any = true;
        moodleBtn.setEnabled(any);
    }
    reportBtn.setEnabled(have);
    copyBtn.setEnabled(have);
    repaint();
}

void MainComponent::showSideTab(int t) {
    sideTab = t;
    right.tabF.setToggleState(t == 0, juce::dontSendNotification);
    right.tabG.setToggleState(t == 1, juce::dontSendNotification);
    findings.setVisible(t == 0);
    grade.setVisible(t == 1);
    updateRightNote();
    if (t == 1) grade.refresh();
}

void MainComponent::updateRightNote() {
    Item* it = cur();
    juce::String n;
    if (it && it->state == Item::State::Ready) {
        if (sideTab == 0) {
            int f = 0, w = 0;
            for (const auto& c : it->checks) { if (c.status == Status::Fail) ++f; else if (c.status == Status::Warn) ++w; }
            n = TF("{1} fail · {2} warn", f, w);
        } else {
            const auto& gr = lib.presets()[(size_t)lib.presetIndex()].grading;
            n = (gr.mode == Grading::Mode::Grade ? TF("Grade {1}", it->result.grade) : TF("{1} points", formatNumber(it->result.exercisePoints)))
              + (it->result.passed ? T(" · passed") : T(" · not passed"));
        }
    }
    right.note = n;
    right.repaint();
}

// ---------------------------------------------------------------------------------------------------------------------
// panels: fold to a strip, zoom over the window

juce::Component* MainComponent::panelComponent(int id) {
    switch (id) {
        case pWork: return &work; case pMeters: return &meters; case pView: return &view;
        case pProject: return &project; case pMarkers: return &markers; case pRight: return &right;
        default: return nullptr;
    }
}

int MainComponent::panelUnderMouse() {
    const auto pos = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().toInt();
    for (int i = 0; i < kPanels; ++i) {
        auto* c = panelComponent(i);
        if (c && c->isShowing() && c->getScreenBounds().contains(pos)) return i;
    }
    // the transport row belongs to the waveform
    for (juce::Component* t : { (juce::Component*)&playBtn, (juce::Component*)&timeDisplay, (juce::Component*)&prev, (juce::Component*)&next })
        if (t->isShowing() && t->getScreenBounds().expanded(0, 6).contains(pos)) return pView;
    return -1;
}

void MainComponent::toggleCollapsed(int id) {
    if (id < 0 || id >= kPanels || id == pView) return;
    if (zoomed >= 0) zoomed = -1;   // folding from a zoomed panel: back to the layout
    collapsed[id] = !collapsed[id];
    saveSettings();
    resized();
    repaint();
}

void MainComponent::toggleZoom(int id) {
    if (zoomed >= 0) zoomed = -1;
    else if (id >= 0 && id < kPanels) { zoomed = id; collapsed[id] = false; }
    resized();
    repaint();
}

void MainComponent::Strip::paint(juce::Graphics& g) {
    const auto& p = pal();
    drawPanel(g, getLocalBounds().toFloat(), over ? p.btnHi : p.tb);
    g.setColour(p.ln); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 10.0f, 1.0f);
    g.setColour(over ? p.ink : p.mu);
    // the arrow points where the panel opens to
    juce::Path a;
    if (upright) {
        const float cx = getWidth() * 0.5f, cy = 18.0f;
        a.startNewSubPath(cx - 2.5f, cy - 5.0f); a.lineTo(cx + 2.5f, cy); a.lineTo(cx - 2.5f, cy + 5.0f);
        if (getX() > getParentWidth() / 2) a.applyTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi, cx, cy));   // the right column opens to the left
    } else {
        const float cx = 18.0f, cy = getHeight() * 0.5f;
        a.startNewSubPath(cx - 5.0f, cy - 2.5f); a.lineTo(cx, cy + 2.5f); a.lineTo(cx + 5.0f, cy - 2.5f);
        a.applyTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi, cx, cy));   // opens upwards
    }
    g.strokePath(a, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setFont(uiFont(12.0f, true));
    if (upright) {
        // the name upright, read from bottom to top
        juce::Graphics::ScopedSaveState st(g);
        g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, getWidth() * 0.5f, getHeight() * 0.5f));
        const auto r = juce::Rectangle<float>((float)getHeight(), (float)getWidth()).withCentre({ getWidth() * 0.5f, getHeight() * 0.5f });
        g.drawText(title, r.reduced(40.0f, 0.0f), juce::Justification::centredRight, true);
    } else {
        g.drawText(title, getLocalBounds().withTrimmedLeft(34).reduced(4, 0), juce::Justification::centredLeft, true);
    }
}

void MainComponent::PanelTools::paint(juce::Graphics& g) {
    const auto& p = pal();
    auto r = getLocalBounds().toFloat();
    for (int k = 0; k < 2; ++k) {
        const auto b = r.removeFromLeft(r.getWidth() / (2 - k)).reduced(1.0f);
        if (over == k) { g.setColour(p.ink.withAlpha(0.10f)); g.fillRoundedRectangle(b, 5.0f); }
        g.setColour(over == k ? p.ink : p.mu);
        const auto c = b.getCentre();
        juce::Path s;
        if (k == 0) {   // fold: a line (like a minimised window)
            s.startNewSubPath(c.x - 5.0f, c.y + 3.5f); s.lineTo(c.x + 5.0f, c.y + 3.5f);
        } else if (!zoomedState) {   // zoom: four corners outwards
            const float d = 5.0f, l = 3.0f;
            for (auto [sx, sy] : { std::pair { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } }) {
                s.startNewSubPath(c.x + sx * d, c.y + sy * (d - l)); s.lineTo(c.x + sx * d, c.y + sy * d); s.lineTo(c.x + sx * (d - l), c.y + sy * d);
            }
        } else {   // zoomed: four corners inwards (back)
            const float d = 5.0f, l = 3.0f;
            for (auto [sx, sy] : { std::pair { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } }) {
                s.startNewSubPath(c.x + sx * (d - l), c.y + sy * (d - l) - sy * l); s.lineTo(c.x + sx * (d - l), c.y + sy * (d - l)); s.lineTo(c.x + sx * (d - l) + sx * l, c.y + sy * (d - l));
            }
        }
        g.strokePath(s, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

void MainComponent::setFocus(bool on) {
    focusBtn.setToggleState(on, juce::dontSendNotification);
    meters.setVisible(page == Page::Review && !on);
    project.setVisible(page == Page::Review && showsProject());
    projectDivider.setVisible(page == Page::Review && showsProject());
    saveSettings();
    resized();
    repaint();
}

void MainComponent::showPage(Page p) {
    page = p;
    tabStart.setToggleState(p == Page::Start, juce::dontSendNotification);
    tabReview.setToggleState(p == Page::Review, juce::dontSendNotification);
    tabFinish.setToggleState(p == Page::Finish, juce::dontSendNotification);
    const bool review = p == Page::Review;
    for (juce::Component* c : { (juce::Component*)&view, (juce::Component*)&work, (juce::Component*)&right, (juce::Component*)&markers,
                                (juce::Component*)&prev, (juce::Component*)&prevFile, (juce::Component*)&nextFile, (juce::Component*)&workDivider, (juce::Component*)&findDivider, (juce::Component*)&markerDivider, (juce::Component*)&timeDisplay, (juce::Component*)&playBtn, (juce::Component*)&next, (juce::Component*)&zoomOut,
                                (juce::Component*)&zoomIn, (juce::Component*)&addMarker, (juce::Component*)&ignore,
                                (juce::Component*)&viewWave, (juce::Component*)&viewXray, (juce::Component*)&pictureBtn, (juce::Component*)&stereoBtn, (juce::Component*)&focusBtn,
                                (juce::Component*)&monitor, (juce::Component*)&dim1, (juce::Component*)&dim2 })
        c->setVisible(review);
    meters.setVisible(review && !focusBtn.getToggleState());
    project.setVisible(review && showsProject());
    projectDivider.setVisible(review && showsProject());
    chooseBtn.setVisible(p == Page::Start);
    modeTeach.setVisible(p == Page::Start);
    modeStudio.setVisible(p == Page::Start);
    qcListBtn.setVisible(p == Page::Finish);
    startPreset.setVisible(false);
    quickSetup.setVisible(p == Page::Start);
    if (p == Page::Start) { quickSetup.setStudio(studio); quickSetup.refresh(); }
    renameBtn.setVisible(p == Page::Start && lib.size() > 0);
    resumeBtn.setVisible(p == Page::Start && lib.size() == 0 && lastSession.isObject() && !lastSession.hasProperty("folio"));
    updateFolioButtons();
    exportBtn.setVisible(p == Page::Finish);
    moodleBtn.setVisible(p == Page::Finish && !studio);
    sheetsBtn.setVisible(p == Page::Finish && !studio);
    right.tabG.setVisible(!studio);
    reportBtn.setVisible(p == Page::Finish);
    copyBtn.setVisible(p == Page::Finish);
    selectAllBtn.setVisible(p == Page::Finish);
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
    stopTour(false);
    if (abRef) { abRef = false; flash.clear(); flashUntil = 0; }   // the new file is heard, not the reference
    player.stop();
    lib.select(i);
    player.setPosition(0.0);
    refreshAll();
    grabKeyboardFocus();
}

void MainComponent::removeFiles(std::vector<int> rows) {
    if (rows.empty()) return;
    lib.remove(rows);
    if (renameWin && renameWin->isVisible()) { std::vector<int> all; for (int i = 0; i < lib.size(); ++i) all.push_back(i); renameWin->view().setItems(all); }
    else renameWin.reset();   // its list of files is no longer right
}

void MainComponent::showRename(std::vector<int> items) {
    if (items.empty()) for (int i = 0; i < lib.size(); ++i) items.push_back(i);
    if (items.empty()) return;
    if (!renameWin) renameWin = std::make_unique<RenameWindow>(lib, items);
    else renameWin->view().setItems(items);
    renameWin->setVisible(true);
    renameWin->toFront(true);
}

void MainComponent::showPicture(bool show) {
    if (!pictureWin) {
        if (!show) return;
        pictureWin = std::make_unique<PictureWindow>();
        auto& pv = pictureWin->view();
        pv.getTime = [this] { return player.position(); };
        pv.onSeek = [this](double t) { seek(t); };
        pv.setSnap(pictureSnap);
        pv.onPictureOffChanged = [this](bool o) { if (Item* it = cur()) { it->pictureOff = o; lib.reviewChanged(*it); } };
        pv.onSnapChanged = [this](int m) { pictureSnap = m; saveSettings(); };
        pv.onReelChanged = [this] {
            if (lib.sharedReel) { saveSettings(); lib.startSyncAll(); }   // the shared picture is kept in the settings
            else if (auto* it = cur()) { lib.reviewChanged(*it); lib.startSync(*it); }
        };
        pv.onShareChanged = [this](bool on) {
            if (on) { Item* it = cur(); lib.sharedReel = it && it->reel ? it->reel : std::make_shared<Reel>(); }
            else lib.sharedReel.reset();
            saveSettings();
            shownReel.reset(); shownLen = -1;   // show it again
            updatePicture();
        };
    }
    pictureWin->setVisible(show);
    if (show) { updatePicture(); pictureWin->toFront(true); }
    pictureBtn.setToggleState(show, juce::dontSendNotification);
}

void MainComponent::updatePicture() {
    if (!pictureWin || !pictureWin->isVisible()) return;
    Item* it = cur();
    if (it && !it->reel) it->reel = std::make_shared<Reel>();
    pictureWin->view().setShared(lib.sharedReel != nullptr);
    pictureWin->view().setPictureOff(it && it->pictureOff);
    const double len = it && it->state == Item::State::Ready ? it->report.durationSec : 0.0;
    // only re-set when the file (or what is known about it) changes: keeps the decoded frame
    const std::shared_ptr<Reel> r = lib.sharedReel ? lib.sharedReel : (it ? it->reel : nullptr);
    const double tc = it ? it->tcStart : 0.0;
    if (r == shownReel && len == shownLen && tc == shownTc && fps == shownFps) return;
    shownReel = r; shownLen = len; shownTc = tc; shownFps = fps;
    pictureWin->view().setReel(r, len, tc, fps);
    pictureWin->setName(T("MARK Picture") + (it ? " · "_u + it->displayName() : juce::String()));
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
    m.text = tr("Note");
    it->markers.push_back(m);
    std::stable_sort(it->markers.begin(), it->markers.end(), [](const Marker& a, const Marker& b) { return a.time < b.time; });
    lib.reviewChanged(*it);
    markers.refresh();
    view.setSelectedMarker(m.id);
    markers.edit(m.id);
    view.repaint();
}

void MainComponent::applyMonitor() {
    player.setMonitor(monitor.getValue(), dim1.getToggleState() ? -10.0 : dim2.getToggleState() ? -20.0 : 0.0);
    const double v = monitor.getValue();
    flash = v <= -59.9 ? T("Listening level: off") : TF("Listening level {1} dB", (v > 0 ? "+" : "") + juce::String(v, 1)) + (player.dimDb() < 0 ? " · Dim "_u + juce::String((int)player.dimDb()) + " dB" : juce::String());   // i18n: no
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 1500.0;
    repaint(footerArea());
}

void MainComponent::toggleIgnore() {
    Item* it = cur();
    const int id = markers.selectedId();
    if (!it || id < 0) return;
    // several selected: all get the state the first one changes to
    const std::vector<int> ids = markers.selectedIds();
    bool to = true; for (auto& m : it->markers) if (m.id == id) to = !m.ignored;
    for (auto& m : it->markers) if (m.id == id || std::find(ids.begin(), ids.end(), m.id) != ids.end()) m.ignored = to;
    lib.reviewChanged(*it);
    markers.refresh(); view.repaint();
}

void MainComponent::deleteMarker() { for (int id : markers.selectedIds()) deleteMarker(id); }   // every selected marker

// a marker is deleted, whoever set it; MARK remembers a deleted automatic one, so it does not come back with the next
// analysis ("Reset the review" with markers brings them all back). I only ignores (kept in the list, struck through)
void MainComponent::deleteMarker(int id) {
    Item* it = cur();
    if (!it || id < 0) return;
    for (size_t i = 0; i < it->markers.size(); ++i)
        if (it->markers[i].id == id) {
            if (it->markers[i].automatic) it->deletedAutos.push_back({ it->markers[i].check, it->markers[i].time });
            it->markers.erase(it->markers.begin() + (long)i);
            break;
        }
    lib.reviewChanged(*it);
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
    chooser = std::make_unique<juce::FileChooser>(T("MARK: choose the files to check"), juce::File(), Library::wildcard());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories | juce::FileBrowserComponent::canSelectMultipleItems,
        [this](const juce::FileChooser& fc) {
            const auto files = fc.getResults();
            if (files.isEmpty()) return;
            addFiles(files);
        });
}

std::vector<Item*> MainComponent::selectedItems() {
    std::vector<Item*> v;
    for (int r : work.selectedRows()) if (r >= 0 && r < lib.size() && lib.at(r).state == Item::State::Ready) v.push_back(&lib.at(r));
    if (v.empty() && cur() && cur()->state == Item::State::Ready) v.push_back(cur());
    return v;
}

void MainComponent::exportSelection(ExportWhat what) {
    auto items = selectedItems();
    if (items.empty()) return;
    const Preset preset = lib.presets()[(size_t)lib.presetIndex()];
    auto done = [this](int written, const juce::String& error, const juce::File& where) {
        flash = error.isNotEmpty() ? error
              : TF(written == 1 ? "Saved {1} file to {2}" : "Saved {1} files to {2}", written, where.getFileName())
                + T(" · REAPER: View > Region/Marker Manager > Import");
        flashUntil = juce::Time::getMillisecondCounterHiRes() + 7000.0;
        if (written > 0) lastExportFolder = where;   // File > Show the last export
        repaint();
    };
    if (items.size() == 1 && what != ExportWhat::Both) {
        // one file: save as, with the suggested name next to the submission
        Item* it = items[0];
        const juce::File folder = it->file.getParentDirectory();
        const juce::File suggestion = what == ExportWhat::Markers ? markersFileFor(*it, folder) : what == ExportWhat::QcList ? qcListFileFor(*it, folder) : reportFileFor(*it, folder);
        chooser = std::make_unique<juce::FileChooser>(T(what == ExportWhat::Markers ? "MARK: save the REAPER markers" : what == ExportWhat::QcList ? "MARK: save the QC list" : "MARK: save the report"),
                                                      suggestion, what == ExportWhat::Report ? "*.html" : "*.csv");
        juce::Component::SafePointer<MainComponent> self(this);
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [self, it, what, preset, done](const juce::FileChooser& fc) {
                juce::File f = fc.getResult();
                if (self == nullptr || f == juce::File()) return;
                const juce::String ext = what == ExportWhat::Report ? "html" : "csv";
                if (!f.hasFileExtension(ext)) f = f.withFileExtension(ext);
                const bool ok = what == ExportWhat::Markers ? f.replaceWithText(juce::String::fromUTF8(reaperCsv(it->markers, it->tcStart).c_str()), false, false, "\n")
                              : what == ExportWhat::QcList ? f.replaceWithText(qcListCsv(*it, self->fps), false, false, "\n")
                                                           : [&] { const SheetLayout l = activeSheetLayout(SheetKind::Report); juce::String e;
                                                                   return writeSheetFiles(f, reportHtml(*it, preset, self->fps, &l), l, e) > 0; }();
                done(ok ? 1 : 0, ok ? juce::String() : T("The file could not be saved."), f.getParentDirectory());
            });
        return;
    }
    // several files (or markers and report): choose a folder, the names come from the submissions
    chooser = std::make_unique<juce::FileChooser>(TF(items.size() == 1 ? "MARK: choose the folder for {1} submission" : "MARK: choose the folder for {1} submissions", (int)items.size()),
                                                  items[0]->file.getParentDirectory());
    juce::Component::SafePointer<MainComponent> self(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [self, items, what, preset, done](const juce::FileChooser& fc) {
            const juce::File dir = fc.getResult();
            if (self == nullptr || !dir.isDirectory()) return;
            juce::String error;
            const int n = exportItems(items, preset, self->fps, what, dir, error);
            done(n, error, dir);
        });
}

void MainComponent::fileMenu(int row) {
    auto items = selectedItems();
    const int n = (int)items.size();
    const juce::String which = n <= 1 ? T(studio ? "for the selected file" : "for the selected assignment")
                                      : TF(studio ? "for the {1} selected files" : "for the {1} selected assignments", n);
    juce::PopupMenu m;
    m.addItem(1, TF("Export markers (REAPER CSV) {1} ...", which), n > 0);
    m.addItem(5, TF("Export QC list (CSV) {1} ...", which), n > 0);
    m.addItem(2, TF("Export report {1} ...", which), n > 0);
    m.addItem(3, TF("Export markers and report {1} ...", which), n > 0);
    m.addSeparator();
    m.addItem(60, n > 1 ? TF("Remove the {1} selected files from the list", n) : T("Remove from the list"), n > 0);
    // a REAPER project by hand: to every selected file (e.g. several renders of one session)
    m.addItem(70, n > 1 ? TF("Assign a REAPER project to the {1} selected files ...", n) : T("Assign a REAPER project ..."), n > 0);
    bool anyRpp = false; for (auto* it : items) if (it->rpp) anyRpp = true;
    m.addItem(71, T("Remove the REAPER project"), anyRpp);
    m.addSeparator();
    m.addItem(80, n > 1 ? TF("Reset the review of the {1} selected files ...", n) : T("Reset the review ..."), n > 0 && !studio);
    m.addItem(81, TF("Reset the reviews of the whole exercise ({1} files) ...", lib.size()), lib.size() > 0 && !studio);
    m.addItem(50, n > 1 ? TF("Rename the {1} selected files ...", n) : T("Rename files ..."), lib.size() > 0);
    if (row >= 0 && row < lib.size() && lib.at(row).report.dolbyE.decoded && lib.at(row).report.dolbyE.programmes.size() > 1) {
        const auto& d = lib.at(row).report.dolbyE;
        juce::PopupMenu pm;
        for (size_t i = 0; i < d.programmes.size(); ++i)
            pm.addItem(100 + (int)i, juce::String((int)i + 1) + ": " + juce::String(d.programmes[i]), true, (int)i == d.programme);
        m.addSeparator();
        m.addSubMenu(TF("Dolby E programme ({1})", d.config), pm);
    }
    m.addSeparator();
   #if JUCE_MAC
    m.addItem(4, T("Show in Finder"), row >= 0);
   #else
    m.addItem(4, T("Show in Explorer"), row >= 0);
   #endif
    juce::Component::SafePointer<MainComponent> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&work).withMousePosition(), [self, row, rows = work.selectedRows()](int cmd) {
        if (self == nullptr) return;
        if (cmd == 1) self->exportSelection(ExportWhat::Markers);
        else if (cmd == 2) self->exportSelection(ExportWhat::Report);
        else if (cmd == 3) self->exportSelection(ExportWhat::Both);
        else if (cmd == 5) self->exportSelection(ExportWhat::QcList);
        else if (cmd == 4 && row < self->lib.size()) self->lib.at(row).file.revealToUser();
        else if (cmd >= 100 && cmd < 200) self->lib.setDolbyProgramme(row, cmd - 100);
        else if (cmd == 50) self->showRename(rows.size() > 1 ? rows : std::vector<int>());
        else if (cmd == 60) self->removeFiles(rows);
        else if (cmd == 70) self->assignRpp(rows);
        else if (cmd == 80) self->resetReviews(rows);
        else if (cmd == 81) { std::vector<int> all; for (int i = 0; i < self->lib.size(); ++i) all.push_back(i); self->resetReviews(all); }
        else if (cmd == 71) { for (int r : rows) if (r >= 0 && r < self->lib.size()) self->lib.detachRpp(self->lib.at(r)); self->refreshAll(); self->resized(); }
    });
}

// reviews back to the start (asks first; Bernd's own markers only when he says so)
void MainComponent::resetReviews(std::vector<int> rows) {
    if (rows.empty()) return;
    const int n = (int)rows.size();
    juce::Component::SafePointer<MainComponent> self(this);
    auto opts = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon)
        .withTitle(n == 1 ? T("Reset the review") : TF("Reset {1} reviews", n))
        .withMessage(T("QC decision, points, days late, feedback text and ignored findings go back to MARK's suggestion. The analysis stays. This cannot be undone."))
        .withButton(T("Reset, keep my markers"), 1).withButton(T("Reset with my markers"), 2).withButton(T("Cancel"), 0).withAssociatedComponent(this);
    juce::AlertWindow::showAsync(opts, [self, rows](int r) {
        if (self == nullptr || r == 0) return;
        for (int i : rows) if (i >= 0 && i < self->lib.size()) self->lib.resetReview(self->lib.at(i), r == 2);
        self->lib.saveDirtyReviews();
        self->markers.refresh();
        self->refreshAll();
    });
}

// a REAPER project chosen by hand, for the given rows (none: the selected file)
void MainComponent::assignRpp(std::vector<int> rows) {
    if (rows.empty() && lib.selected() >= 0) rows.push_back(lib.selected());
    if (rows.empty()) return;
    const juce::File start = lib.at(rows[0]).file.getParentDirectory();
    auto fc = std::make_shared<juce::FileChooser>(T("Assign a REAPER project"), start, "*.rpp");
    juce::Component::SafePointer<MainComponent> self(this);
    fc->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self, fc, rows](const juce::FileChooser& c) {
        if (self == nullptr || c.getResult() == juce::File()) return;
        for (int r : rows) {
            if (r < 0 || r >= self->lib.size()) continue;
            juce::String err;
            if (!self->lib.attachRpp(self->lib.at(r), c.getResult(), err)) break;
        }
        self->refreshAll(); self->resized();
    });
}

// the next file (after the selected one, round the list) that is analysed and not reviewed yet
void MainComponent::startTour() {
    Item* it = cur();
    if (!it || it->state != Item::State::Ready || player.length() <= 0) return;
    std::vector<const Marker*> ms;
    for (const auto& m : it->markers)
        if (!m.ignored && (markerKind(m) & markers.filter()) != 0) ms.push_back(&m);
    std::sort(ms.begin(), ms.end(), [](const Marker* a, const Marker* b) { return a->time < b->time; });
    tour.clear();
    for (const auto* m : ms) {
        const double from = std::max(0.0, m->time - 2.0);
        const double to = std::min(player.length(), m->end > m->time ? m->end + 1.0 : m->time + 3.0);
        // spots that overlap play as one
        if (!tour.empty() && from <= tour.back().to) { tour.back().to = std::max(tour.back().to, to); continue; }
        tour.push_back({ from, to, m->id, juce::String::fromUTF8(m->text.c_str()) });
    }
    if (tour.empty()) { flash = T("No markers to play"); flashUntil = juce::Time::getMillisecondCounterHiRes() + 2000.0; repaint(); return; }
    tourAt = -1;
    tourStep();
}

void MainComponent::tourStep() {
    if (++tourAt >= (int)tour.size()) { stopTour(true); flash = T("All problem spots played"); flashUntil = juce::Time::getMillisecondCounterHiRes() + 2500.0; repaint(); return; }
    const auto& s = tour[(size_t)tourAt];
    markers.select(s.markerId);
    tourBtn.setToggleState(true, juce::dontSendNotification);   // lit while the spots play
    seek(s.from);
    player.play();
    flash = TF("Spot {1} of {2}: {3}  (L: stop)", tourAt + 1, (int)tour.size(), s.text);
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 1e9;   // until the tour ends
    repaint(footerArea());
}

void MainComponent::stopTour(bool stopPlayer) {
    if (tourAt < 0) return;
    tourAt = -1;
    tour.clear();
    tourBtn.setToggleState(false, juce::dontSendNotification);
    if (stopPlayer) player.stop();
    flash.clear(); flashUntil = 0;
    repaint(footerArea());
}

void MainComponent::toggleVoiceNote() {
    if (recMode == RecMode::Note) { finishRecording(); return; }
    if (recMode != RecMode::None) return;
    Item* it = cur();
    if (!it || it->state != Item::State::Ready) return;
    // the selected marker, else a new own marker at the playhead
    int id = markers.selectedId();
    if (id < 0) {
        Marker m;
        m.id = it->nextMarkerId++;
        m.time = player.position();
        m.status = Status::Warn;
        m.text = tr("Voice note");
        it->markers.push_back(m);
        std::stable_sort(it->markers.begin(), it->markers.end(), [](const Marker& a, const Marker& b) { return a.time < b.time; });
        id = m.id;
        lib.reviewChanged(*it);
        markers.refresh();
        markers.select(id);
    }
    player.stop();   // the loudspeakers would be in the recording
    juce::String err;
    if (!rec.start(err)) { flash = err; flashUntil = juce::Time::getMillisecondCounterHiRes() + 5000.0; repaint(footerArea()); return; }
    recMode = RecMode::Note;
    noteMarker = id;
    noteItemFile = it->file;
}

void MainComponent::playVoiceNote() {
    Item* it = cur();
    const int id = markers.selectedId();
    if (!it || id < 0) return;
    for (const auto& m : it->markers) {
        if (m.id != id || m.voiceNote.empty()) continue;
        const juce::File f(juce::String::fromUTF8(m.voiceNote.c_str()));
        if (!f.existsAsFile()) { flash = T("The voice note's file is missing."); flashUntil = juce::Time::getMillisecondCounterHiRes() + 3000.0; repaint(footerArea()); return; }
        player.stop();
        if (!noteDm) { noteDm = std::make_unique<juce::AudioDeviceManager>(); noteDm->initialiseWithDefaultDevices(0, 2); noteDm->addAudioCallback(&notePlayer); }
        notePlayer.play(f);
        return;
    }
}

void MainComponent::toggleDictation() {
    if (recMode == RecMode::Dictate) { finishRecording(); return; }
    if (recMode != RecMode::None || dictating || studio) return;
    Item* it = cur();
    if (!it || it->state != Item::State::Ready) return;
    if (!Library::modelFile("ggml-small.bin").existsAsFile()) {   // i18n: no
        juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon)
            .withTitle(T("Dictation")).withMessage(T("To write down what you say, MARK needs the speech models (once, about 600 MB, they stay on this computer). Download them now?"))
            .withButton(T("Download"), 1).withButton(T("Cancel"), 0).withAssociatedComponent(this),
            [self = juce::Component::SafePointer<MainComponent>(this)](int r) { if (self && r == 1) { self->lib.downloadSpeechModels(); self->refreshAll(); } });
        return;
    }
    player.stop();
    juce::String err;
    if (!rec.start(err)) { flash = err; flashUntil = juce::Time::getMillisecondCounterHiRes() + 5000.0; repaint(footerArea()); return; }
    recMode = RecMode::Dictate;
    grade.setDictating(true);
    noteItemFile = it->file;
    showSideTab(1);
}

void MainComponent::finishRecording() {
    const RecMode mode = recMode;
    recMode = RecMode::None;
    grade.setDictating(false);
    const double fs = rec.sampleRate();
    auto x = rec.stop();
    flash.clear(); flashUntil = 0;
    if (x.size() < (size_t)(fs * 0.3)) { flash = T("Nothing was recorded."); flashUntil = juce::Time::getMillisecondCounterHiRes() + 2500.0; repaint(footerArea()); return; }
    Item* it = nullptr;
    for (int i = 0; i < lib.size(); ++i) if (lib.at(i).file == noteItemFile) it = &lib.at(i);
    if (!it) return;
    if (mode == RecMode::Note) {
        const juce::File f = lib.voiceNoteFile(*it, noteMarker);
        if (!writeVoiceWav(f, x, fs)) { flash = TF("Could not write {1}", f.getFileName()); flashUntil = juce::Time::getMillisecondCounterHiRes() + 4000.0; repaint(footerArea()); return; }
        for (auto& m : it->markers) if (m.id == noteMarker) m.voiceNote = f.getFullPathName().toStdString();
        lib.reviewChanged(*it);
        markers.refresh(); view.repaint();
        flash = TF("Voice note saved ({1} s)", juce::String((double)x.size() / fs, 1));
        flashUntil = juce::Time::getMillisecondCounterHiRes() + 2500.0;
        repaint(footerArea());
        return;
    }
    // dictation: Whisper in the background, then the text goes in at the cursor of the feedback
    dictating = true;
    flash = T("Writing down what you said ...");
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 1e9;
    repaint(footerArea());
    const std::string lang = feedbackLang == "de" ? "de" : "en";   // i18n: no
    const std::string model = Library::modelFile("ggml-small.bin").getFullPathName().toStdString();   // i18n: no
    const juce::File itemFile = noteItemFile;
    juce::Component::SafePointer<MainComponent> self(this);
    juce::Thread::launch([self, x = std::move(x), fs, lang, model, itemFile] {
        std::string err;
        const std::string text = dictate(x, fs, model, lang, err);
        juce::MessageManager::callAsync([self, text, err, itemFile] {
            if (!self) return;
            self->dictating = false;
            self->flash.clear(); self->flashUntil = 0;
            Item* now = self->cur();
            if (!err.empty() || text.empty()) {
                self->flash = err.empty() ? T("Nothing understood.") : T(err.c_str());
                self->flashUntil = juce::Time::getMillisecondCounterHiRes() + 3500.0;
            } else if (!now || now->file != itemFile) {
                // another file is selected now: the text goes to the end of that file's feedback
                for (int i = 0; i < self->lib.size(); ++i) if (self->lib.at(i).file == itemFile) {
                    auto& it = self->lib.at(i);
                    it.comment += (it.comment.empty() ? "" : " ") + text;
                    it.reviewed = true;
                    self->lib.reviewChanged(it);
                }
                self->flash = T("Dictation added to the file it was spoken for");
                self->flashUntil = juce::Time::getMillisecondCounterHiRes() + 3000.0;
            } else {
                auto& ed = self->grade.commentEditor();
                const juce::String before = ed.getText().substring(0, ed.getCaretPosition());
                const bool space = before.isNotEmpty() && !juce::CharacterFunctions::isWhitespace(before.getLastCharacter());
                ed.insertTextAtCaret((space ? " " : "") + juce::String::fromUTF8(text.c_str()));
                ed.grabKeyboardFocus();
            }
            self->repaint(self->footerArea());
        });
    });
}

// one sentence to the feedback of every file with this finding (warning or fail, not ignored); a file whose feedback
// has the sentence already is left as it is
void MainComponent::commentForAll(const std::string& checkId) {
    std::vector<int> with;
    juce::String label;
    for (int i = 0; i < lib.size(); ++i) {
        const Item& it = lib.at(i);
        if (it.state != Item::State::Ready) continue;
        for (const auto& c : it.checks)
            if (c.id == checkId && (c.status == Status::Warn || c.status == Status::Fail)) { with.push_back(i); if (label.isEmpty()) label = T(c.label.c_str()); break; }
    }
    if (with.empty()) return;
    const CheckHelp help = checkHelp(feedbackLang, juce::String(checkId));
    const juce::String start = label + ": " + (help.how.isNotEmpty() ? help.how : juce::String());
    auto* w = new juce::AlertWindow(T("One sentence for every file with this finding"),
                                    TF(with.size() == 1 ? "{1}: goes to the end of the feedback of {2} file (where it is not in it yet)."
                                                        : "{1}: goes to the end of the feedback of {2} files (where it is not in it yet).", label, (int)with.size()),
                                    juce::MessageBoxIconType::QuestionIcon, this);
    w->addTextEditor("text", start.trim());
    if (auto* ed = w->getTextEditor("text")) { ed->setMultiLine(true, true); ed->setReturnKeyStartsNewLine(true); ed->setSize(520, 90); }
    w->addButton(T("Add"), 1, juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier, 0));
    w->addButton(T("Cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> self(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([self, w, with](int r) {
        const juce::String text = w->getTextEditorContents("text").trim();
        if (!self || r != 1 || text.isEmpty()) return;
        int added = 0;
        for (int i : with) {
            if (i >= self->lib.size()) continue;
            auto& it = self->lib.at(i);
            const juce::String c = juce::String::fromUTF8(it.comment.c_str());
            if (c.contains(text)) continue;
            it.comment = (c.trim().isEmpty() ? text : c.trimEnd() + "\n" + text).toStdString();
            self->lib.reviewChanged(it);
            ++added;
        }
        self->grade.refresh();
        self->flash = TF(added == 1 ? "Added to {1} feedback" : "Added to {1} feedbacks", added);
        self->flashUntil = juce::Time::getMillisecondCounterHiRes() + 2500.0;
        self->repaint(self->footerArea());
    }), true);
}

static juce::String referenceKey(const Preset& p) { return "reference." + juce::String::fromUTF8(p.name.c_str()); }   // i18n: no

void MainComponent::chooseReference() {
    const Preset& p = lib.presets()[(size_t)lib.presetIndex()];
    auto fc = std::make_shared<juce::FileChooser>(TF("The reference mix for {1}", T(juce::String::fromUTF8(p.name.c_str()))),
                                                  refFile.existsAsFile() ? refFile : juce::File(), Library::wildcard());
    juce::Component::SafePointer<MainComponent> self(this);
    fc->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self, fc](const juce::FileChooser& c) {
        if (!self || !c.getResult().existsAsFile()) return;
        const Preset& pr = self->lib.presets()[(size_t)self->lib.presetIndex()];
        self->settings.getUserSettings()->setValue(referenceKey(pr), c.getResult().getFullPathName());
        self->referenceOff();
        self->loadReference(c.getResult());
    });
}

void MainComponent::loadReference(const juce::File& f) {
    refLoading = true;
    refFile = f;
    juce::MessageManager::callAsync([sp = juce::Component::SafePointer<MainComponent>(this)] { if (sp) sp->lib.startSyncAll(); });   // the sync check measures against it
    refAudio.reset();
    flash = TF("Loading the reference {1} ...", f.getFileName());
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 1e9;
    repaint(footerArea());
    juce::Component::SafePointer<MainComponent> self(this);
    juce::Thread::launch([self, f] {
        // read it (any format JUCE reads) and measure its loudness
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f));
        auto a = std::make_shared<Audio>();
        double lufs = -1e9;
        if (rd && rd->lengthInSamples > 0 && rd->numChannels > 0) {
            const int n = (int)std::min<juce::int64>(rd->lengthInSamples, (juce::int64)(rd->sampleRate * 3600.0));
            juce::AudioBuffer<float> buf((int)rd->numChannels, n);
            rd->read(&buf, 0, n, 0, true, true);
            a->sampleRate = rd->sampleRate;
            for (int c = 0; c < buf.getNumChannels(); ++c) a->ch.emplace_back(buf.getReadPointer(c), buf.getReadPointer(c) + n);
            lufs = analyze(*a).integratedLufs;
        }
        juce::MessageManager::callAsync([self, a, lufs, f] {
            if (!self || self->refFile != f) return;
            self->refLoading = false;
            self->flash.clear(); self->flashUntil = 0;
            if (a->ch.empty()) { self->flash = TF("Could not read {1}", f.getFileName()); self->flashUntil = juce::Time::getMillisecondCounterHiRes() + 3000.0; self->repaint(self->footerArea()); return; }
            self->refAudio = a;
            self->refLufs = lufs;
            self->toggleReference();   // straight to it
        });
    });
}

void MainComponent::referenceOff() {
    if (!abRef) return;
    abRef = false;
    const double pos = player.position();
    const bool was = player.isPlaying();
    player.setAudio(playerAudio);
    player.setPosition(std::min(pos, player.length()));
    if (was) player.play();
    flash.clear(); flashUntil = 0;
    repaint(footerArea());
}

void MainComponent::toggleReference() {
    if (abRef) { referenceOff(); flash = T("A: the submission"); flashUntil = juce::Time::getMillisecondCounterHiRes() + 1500.0; return; }
    Item* it = cur();
    if (!it || it->state != Item::State::Ready || !playerAudio || refLoading) return;
    const Preset& p = lib.presets()[(size_t)lib.presetIndex()];
    const juce::File want(settings.getUserSettings()->getValue(referenceKey(p)));
    if (!want.existsAsFile()) { chooseReference(); return; }
    if (!refAudio || refFile != want) { loadReference(want); return; }
    // the reference at the submission's loudness (only lowered or raised as a whole; no limiter)
    double gainDb = 0.0;
    if (refLufs > -90 && it->report.integratedLufs > -90) gainDb = juce::jlimit(-30.0, 30.0, it->report.integratedLufs - refLufs);
    auto a = std::make_shared<Audio>(*refAudio);
    const float g = juce::Decibels::decibelsToGain((float)gainDb);
    for (auto& c : a->ch) for (auto& v : c) v *= g;
    const double pos = player.position();
    const bool was = player.isPlaying();
    player.setAudio(a);
    player.setPosition(std::min(pos, player.length()));
    if (was) player.play();
    abRef = true;
    flash = TF("A: reference {1} ({2} dB to the same loudness) - A: back", refFile.getFileName(), (gainDb >= 0 ? "+" : "") + juce::String(gainDb, 1));
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 1e9;
    repaint(footerArea());
}

void MainComponent::nextToReview() {
    const int n = lib.size();
    for (int k = 1; k <= n; ++k) {
        const int i = (lib.selected() + k) % std::max(1, n);
        const Item& it = lib.at(i);
        // not reviewed yet, or a criterion added after its review still open
        if (it.state == Item::State::Ready && (!it.reviewed || !lib.openCriteria(it).empty()) && i != lib.selected()) { selectFile(i); grabKeyboardFocus(); return; }
    }
    grabKeyboardFocus();
    flash = T("Every file is reviewed");
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 2500.0;
    repaint();
}

void MainComponent::flashVerdict() {
    if (Item* it = cur()) {
        static const char* names[] = { N("Approved"), N("Approved with notes"), N("Needs correction") };
        flash = it->qcChoice < 0 ? TF("QC: MARK's suggestion ({1})", T(names[(int)it->qc()])) : TF("QC: {1}", T(names[(int)it->qc()]));
        flashUntil = juce::Time::getMillisecondCounterHiRes() + 2000.0;
        repaint();
    }
}

void MainComponent::stepFile(int dir) {
    const int i = lib.selected() + dir;
    if (i >= 0 && i < lib.size()) selectFile(i);
}

void MainComponent::copyFindings() {
    Item* it = cur();
    if (!it || it->state != Item::State::Ready) return;
    juce::String t;
    t << it->file.getFileName() << "\n" << T(lib.presets()[(size_t)lib.presetIndex()].name) << "\nQC: " << juce::String::fromUTF8(verdictText(it->qc())) << "\n\n";   // i18n: no
    for (const auto& c : it->checks) {
        t << statusText(c.status).paddedRight(' ', 6) << c.label << ": " << c.value;
        if (!c.hint.empty()) t << " - " << c.hint;
        t << "\n";
    }
    t << "\n" << T("Markers") << "\n";
    int n = 0;
    for (const auto& m : it->markers) { ++n; if (!m.ignored) t << n << "  " << formatTimecode(it->tcStart + m.time, fps) << "  " << m.text << "\n"; }
    juce::SystemClipboard::copyTextToClipboard(t);
    flash = T("Findings copied");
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
    if (page == Page::Review) meters.update(playerAudio, player.position(), playing);
    // recording: the time and the level in the footer
    if (recMode != RecMode::None) {
        const double s = rec.seconds();
        const int db = (int)std::lround(juce::Decibels::gainToDecibels(rec.level(), -60.0f));
        flash = TF(recMode == RecMode::Note ? "Recording the voice note  {1}  ({2} dB) - N: done" : "Dictating  {1}  ({2} dB) - D: done",
                   juce::String((int)s / 60) + ":" + juce::String((int)s % 60).paddedLeft('0', 2), db);
        flashUntil = juce::Time::getMillisecondCounterHiRes() + 1e9;
        repaint(footerArea());
    }
    // the problem spots: on to the next one at the end of this one; stopped by hand: the tour ends
    if (tourAt >= 0) {
        if (!playing && wasPlaying) stopTour(false);
        else if (playing && player.position() >= tour[(size_t)tourAt].to) tourStep();
    }
    if (playing != wasPlaying) {
        playBtn.setButtonText(T(playing ? "Stop" : "Play"));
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
    // the reviews are written to disk a moment after a change (and when MARK quits)
    if (++saveCounter >= 60) { saveCounter = 0; lib.saveDirtyReviews(); saveSession(); }
    if (saveCounter % 6 == 0) watchGrading();
    if (flashUntil > 0 && juce::Time::getMillisecondCounterHiRes() > flashUntil) { flashUntil = 0; flash.clear(); repaint(footerArea()); }
}

juce::String MainComponent::hintFor(juce::Component* c) const {
    for (; c != nullptr && c != this; c = c->getParentComponent())
        if (c->getProperties().contains("hint")) { const juce::String h = c->getProperties()["hint"].toString(); return T(h); }   // hints are kept in English
    return {};
}

void MainComponent::mouseMove(const juce::MouseEvent& e) {
    juce::String h;
    if (e.eventComponent == this) {
        const auto pos = e.getPosition();
        if (iconArea.contains(pos) || (page == Page::Start && startIconArea.contains(pos)))
            h = TF("MARK · click to switch the look: System / Dark / Light. Now: {1}", T(themeMode == ThemeMode::System ? "System" : themeMode == ThemeMode::Dark ? "Dark" : "Light"));
        else if (linkArea.contains(pos)) h = T("dmajorsound.com · opens the website");
        else if (updateArea.contains(pos) && updatePhase > 0) {
            const juce::String v = juce::String(updTag).trimCharactersAtStart("vV");
            h = updatePhase == 1 ? TF("MARK {1} is out. Click to download and install it - quit MARK before you click Install. Right-click: download only, the download folder, what's new.", v)
              : updatePhase == 2 ? TF("Downloading MARK {1} to {2}. The installer opens when it is there.", v, UpdateCheck::folder().getFullPathName())
              : updatePhase == 3 ? TF("MARK {1} is downloaded. Click to install - quit MARK before you click Install.", v)
                                 : TF("MARK {1} could not be downloaded. Click to try again, right-click to open the page instead.", v);
        }
        else if (page == Page::Start && getLocalBounds().contains(pos)) h = T("Drop the student files or a whole folder anywhere in the window · WAV, AIFF, FLAC, MP3 or M4A");
    } else {
        h = hintFor(e.eventComponent);
    }
    if (h != hint) { hint = h; repaint(footerArea()); }
}

void MainComponent::mouseUp(const juce::MouseEvent& e) {
    if (e.eventComponent != this) return;
    const auto pos = e.getPosition();
    // Finish: click a file to choose it for the exports; Cmd click adds / removes, Shift click a range
    if (page == Page::Finish)
        for (int i = 0; i < (int)finishRows.size(); ++i)
            if (finishRows[(size_t)i].contains(pos)) {
                auto rows = work.selectedRows();
                if (e.mods.isCommandDown()) {
                    auto f = std::find(rows.begin(), rows.end(), i);
                    if (f != rows.end()) rows.erase(f); else rows.push_back(i);
                } else if (e.mods.isShiftDown() && finishAnchor >= 0) {
                    rows.clear();
                    for (int k = std::min(finishAnchor, i); k <= std::max(finishAnchor, i); ++k) rows.push_back(k);
                } else { rows = { i }; lib.select(i); }
                if (!e.mods.isShiftDown()) finishAnchor = i;
                work.selectRows(rows);
                repaint();
                return;
            }
    if (iconArea.contains(pos) || (page == Page::Start && startIconArea.contains(pos))) {
        cycleTheme();
    } else if (linkArea.contains(pos)) {
        juce::URL("https://dmajorsound.com").launchInDefaultBrowser();
    } else if (updateArea.contains(pos) && updatePhase > 0) {
        if (e.mods.isPopupMenu()) updateMenu(); else updateClick();
    }
}

void MainComponent::setUiScale(float f) {
    // the whole window grows sharp (vector drawing); it must still fit on the screen at its smallest size
    float maxF = 2.0f;
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        maxF = (float)std::min(d->userArea.getWidth() * juce::Desktop::getInstance().getGlobalScaleFactor() / 1100.0,
                               d->userArea.getHeight() * juce::Desktop::getInstance().getGlobalScaleFactor() / 720.0);
    f = juce::jlimit(1.0f, std::max(1.0f, std::min(2.0f, maxF)), std::round(f * 4.0f) / 4.0f);
    uiScale = f;
    if (realWindow) {
        juce::Desktop::getInstance().setGlobalScaleFactor(f);
        if (auto* top = getTopLevelComponent()) {
            if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect(top->getScreenBounds())) {
                const auto area = d->userArea;   // in the new (scaled) coordinates
                if (top->getWidth() > area.getWidth() || top->getHeight() > area.getHeight())
                    top->setBounds(area.reduced(10).withSizeKeepingCentre(std::min(top->getWidth(), area.getWidth() - 20), std::min(top->getHeight(), area.getHeight() - 20)));
            }
        }
    }
    saveSettings();
    flash = TF("Interface size {1} %", juce::roundToInt(f * 100));
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 2000.0;
    repaint();
}

// switches MARK's language at once: the texts on screen, the findings and automatic markers (evaluated again),
// the menus, the open settings page; the feedback sheets and the spell check follow
void MainComponent::setAppLanguage(Lang l) {
    if (l == language()) return;
    setLanguage(l);
    feedbackLang = l == Lang::De ? "de" : "en";
    saveSettings();
    retranslateAllWindows(l);
    retranslateTree(*this, l);   // also when not (yet) inside a window
    startPreset.clear(juce::dontSendNotification);
    fillPresetCombo(startPreset, lib.presets(), true);
    startPreset.setSelectedId(lib.presetIndex() + 1, juce::dontSendNotification);
    lib.setPreset(lib.presetIndex());   // checks and automatic markers in the new language
    grade.commentEditor().recheck();
    menuItemsChanged();
   #if JUCE_MAC
    appleExtras.clear();
    appleExtras.addItem(60, T("Settings ..."));
    if (realWindow) juce::MenuBarModel::setMacMainMenu(this, &appleExtras);
   #endif
    if (settingsWin) settingsWin->rebuild();
    if (pictureWin) { shownReel = nullptr; updatePicture(); }
    refreshAll();
    resized();
    repaint();
}

FeedbackInfo MainComponent::feedbackInfo() const {
    FeedbackInfo f; f.lang = feedbackLang; f.teacher = teacher; f.course = course; f.fps = fps;
    return f;
}

SettingsHost MainComponent::settingsHost() {
        SettingsHost h;
        h.getLanguage = [] { return german() ? 0 : 1; };
        h.setLanguage = [this](int i) {
            // later: the settings page that asked is still running its callback
            juce::MessageManager::callAsync([sp = juce::Component::SafePointer<MainComponent>(this), i] { if (sp) sp->setAppLanguage(i == 0 ? Lang::De : Lang::En); });
        };
        h.getTeacher = [this] { return teacher; };
        h.setTeacher = [this](const juce::String& v) { teacher = v; saveSettings(); };
        h.getCourse = [this] { return course; };
        h.setCourse = [this](const juce::String& v) { course = v; saveSettings(); };
        h.getFps = [this] { return fps; };
        h.setFps = [this](double v) { fps = v; view.setFps(v); markers.fps = v; saveSettings(); refreshAll(); };
        h.getTheme = [this] { return themeMode == ThemeMode::Dark ? 1 : themeMode == ThemeMode::Light ? 2 : 0; };
        h.setTheme = [this](int i) { setThemeMode(i == 1 ? ThemeMode::Dark : i == 2 ? ThemeMode::Light : ThemeMode::System); if (settingsWin) settingsWin->repaint(); };
        h.getStudio = [this] { return studio; };
        h.setStudio = [this](bool s) { setStudioMode(s); };
        h.getDefaultTc = [this] { return lib.defaultTcStart(); };
        h.setDefaultTc = [this](double v) { lib.setDefaultTcStart(v); saveSettings(); refreshAll(); };
        h.getUiScale = [this] { return uiScale; };
        h.setUiScale = [this](float f) { setUiScale(f); };
        h.presetsChanged = [this] {
            saveSettings(); refreshAll();
            quickSetup.refresh();   // the Start page shows what the criteria window / the settings changed (one preset, both ways)
            resized(); repaint();
        };
        h.scaleChanged = [this] { saveSettings(); refreshAll(); };
        h.moveDataFolder = [this](juce::File to) { moveDataFolderTo(to); };
        h.exportSettings = [this] { exportSettingsFile(); };
        h.importSettings = [this] { importSettingsFile(); };
        // the sheet preview: the selected file if it is analysed, else an example
        h.sheetHtml = [this](const SheetLayout& l) {
            const Preset& p = lib.presets()[(size_t)lib.presetIndex()];
            const Item* it = lib.current();
            static Item sample[2];
            const bool useCurrent = it != nullptr && it->state == Item::State::Ready;
            if (!useCurrent) { const int k = l.kind == SheetKind::Report ? 1 : 0; sample[k] = sampleItemForSheets(k == 1); it = &sample[k]; }
            return l.kind == SheetKind::Feedback ? feedbackHtml(*it, p, feedbackInfo(), &l) : reportHtml(*it, p, fps, &l);
        };
        h.devices = realWindow ? &player.devices() : nullptr;
        h.lib = &lib;
        return h;
}

// the Start page's "Assessment criteria ...": every value of the quick selection (or of the chosen preset)
void MainComponent::openCriteria() {
    criteriaWin = std::make_unique<CriteriaWindow>(settingsHost(), lib.presetIndex());
    criteriaWin->setVisible(true);
    criteriaWin->toFront(true);
}

void MainComponent::openSettings(int pg) {
    if (!settingsWin) {
        SettingsHost h = settingsHost();
        settingsWin = std::make_unique<SettingsWindow>(std::move(h), pg);
        settingsWin->setVisible(true);
    } else settingsWin->showPage(pg);
}

// ---- the data folder and the settings file ----------------------------------------------------------------------

// asks once, then moves reviews, presets, sessions and layouts into the new folder (MARK uses it from then on)
void MainComponent::moveDataFolderTo(juce::File to) {
    const juce::File target = to == juce::File() ? defaultDataFolder() : to;
    if (target == appDataFolder()) return;
    juce::Component::SafePointer<MainComponent> self(this);
    auto opts = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon).withTitle(T("Move the data folder"))
                    .withMessage(TF("MARK moves all reviews, presets, sessions and sheet layouts to\n{1}\nand uses this folder from now on.", target.getFullPathName()))
                    .withButton(T("Move"), 1).withButton(T("Cancel"), 0).withAssociatedComponent(this);
    juce::AlertWindow::showAsync(opts, [self, to](int r) {
        if (self == nullptr || r != 1) return;
        self->lib.saveDirtyReviews();   // nothing only in memory
        juce::String err;
        if (!moveAppDataFolder(to, err))
            juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon).withTitle(T("Move the data folder"))
                                             .withMessage(err).withButton(T("OK"), 0).withAssociatedComponent(self.getComponent()), nullptr);
        if (self->settingsWin) self->settingsWin->rebuild();
    });
}

// the files that hold MARK's own settings besides the settings file (all in the data folder)
static const char* const kSettingsFiles[] = { "presets.json", "grading_presets.json", "sheet_layouts.json", "rename_templates.json", "texts.json" };   // i18n: no

void MainComponent::exportSettingsFile() {
    saveSettings();
    auto fc = std::make_shared<juce::FileChooser>(T("Export settings"), juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("MARK Settings.marksettings"), "*.marksettings");
    juce::Component::SafePointer<MainComponent> self(this);
    fc->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [self, fc](const juce::FileChooser& c) {
        if (self == nullptr || c.getResult() == juce::File()) return;
        auto* o = new juce::DynamicObject();
        o->setProperty("format", "MARK settings 1");   // i18n: no
        auto* opts = new juce::DynamicObject();
        const auto& all = self->settings.getUserSettings()->getAllProperties();
        for (int i = 0; i < all.size(); ++i) {
            const auto k = all.getAllKeys()[i];
            if (k == "sharedPicture" || k == "updateFolder") continue;   // tied to this Mac's files
            opts->setProperty(k, all.getAllValues()[i]);
        }
        o->setProperty("options", juce::var(opts));
        auto* files = new juce::DynamicObject();
        for (auto* name : kSettingsFiles)
            if (const auto f = appDataFolder().getChildFile(name); f.existsAsFile()) files->setProperty(name, f.loadFileAsString());
        // the sheet logos travel inside the file (their paths belong to this Mac): "@logo:<name>" in the layouts
        auto* logos = new juce::DynamicObject();
        {
            juce::var layouts = juce::JSON::parse(files->getProperty("sheet_layouts.json").toString());
            if (auto* arr = layouts["layouts"].getArray()) {
                for (auto& l : *arr) {
                    const juce::File logo(l["logoPath"].toString());
                    if (l["logoPath"].toString().isEmpty() || !logo.existsAsFile() || logo.getSize() > 4 * 1024 * 1024) continue;
                    juce::MemoryBlock mb;
                    if (!logo.loadFileAsData(mb)) continue;
                    logos->setProperty(logo.getFileName(), juce::Base64::toBase64(mb.getData(), mb.getSize()));
                    if (auto* obj = l.getDynamicObject()) obj->setProperty("logoPath", "@logo:" + logo.getFileName());
                }
                files->setProperty("sheet_layouts.json", juce::JSON::toString(layouts));
            }
        }
        o->setProperty("files", juce::var(files));
        o->setProperty("logos", juce::var(logos));
        const auto out = c.getResult().withFileExtension("marksettings");
        if (!out.replaceWithText(juce::JSON::toString(juce::var(o))))
            juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon).withTitle(T("Export settings"))
                                             .withMessage(TF("Cannot write {1}", out.getFullPathName())).withButton(T("OK"), 0), nullptr);
    });
}

void MainComponent::importSettingsFile() {
    auto fc = std::make_shared<juce::FileChooser>(T("Import settings"), juce::File::getSpecialLocation(juce::File::userDesktopDirectory), "*.marksettings");
    juce::Component::SafePointer<MainComponent> self(this);
    fc->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self, fc](const juce::FileChooser& c) {
        if (self == nullptr || c.getResult() == juce::File()) return;
        const juce::var v = juce::JSON::parse(c.getResult().loadFileAsString());
        if (!v.isObject() || !v["format"].toString().startsWith("MARK settings")) {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon).withTitle(T("Import settings"))
                                             .withMessage(T("This is not a settings file exported by MARK.")).withButton(T("OK"), 0), nullptr);
            return;
        }
        self->lib.saveDirtyReviews();
        auto* s = self->settings.getUserSettings();
        if (auto* opts = v["options"].getDynamicObject())
            for (auto& p : opts->getProperties()) s->setValue(p.name.toString(), p.value);
        s->saveIfNeeded();
        // the logos go into <data folder>/Logos; the layouts point to them
        juce::StringArray logoNames;
        if (auto* logos = v["logos"].getDynamicObject())
            for (auto& p : logos->getProperties()) {
                juce::MemoryOutputStream mo;
                if (!juce::Base64::convertFromBase64(mo, p.value.toString())) continue;
                const juce::File dest = appDataFolder().getChildFile("Logos").getChildFile(p.name.toString().replaceCharacters("/\\:", "___"));
                dest.getParentDirectory().createDirectory();
                if (dest.replaceWithData(mo.getData(), mo.getDataSize())) logoNames.add(p.name.toString());
            }
        if (auto* files = v["files"].getDynamicObject())
            for (auto& p : files->getProperties())
                for (auto* name : kSettingsFiles) {
                    if (p.name.toString() != name) continue;
                    juce::String text = p.value.toString();
                    for (auto& ln : logoNames)   // "@logo:name" -> the file in this Mac's data folder
                        text = text.replace("\"@logo:" + ln + "\"", juce::JSON::toString(appDataFolder().getChildFile("Logos").getChildFile(ln.replaceCharacters("/\\:", "___")).getFullPathName(), true));
                    appDataFolder().getChildFile(name).replaceWithText(text);
                }
        reloadTexts();   // the phrases and help texts from the file
        // everything from the file: options, presets, grading, look, language
        const Lang lang = s->getValue("language", "de") == "en" ? Lang::En : Lang::De;
        self->loadSettings();
        self->applyTheme();
        self->setUiScale(self->uiScale);
        if (lang != language()) self->setAppLanguage(lang);
        else if (self->settingsWin) self->settingsWin->rebuild();
        self->refreshAll();
    });
}

void MainComponent::checkSpellingThen(const std::vector<Item*>& items, std::function<void()> go) {
    int typos = 0, sheets = 0;
    for (Item* it : items) {
        const int n = spell::check(juce::String::fromUTF8(it->comment.c_str()), feedbackLang).size();
        if (n > 0) { typos += n; ++sheets; }
    }
    if (typos == 0) { go(); return; }
    const juce::String msg = TF(typos == 1 ? "{1} possible typo" : "{1} possible typos", typos) + " " + TF(sheets == 1 ? "in {1} feedback text." : "in {1} feedback texts.", sheets)
                           + "\n" + T("They are underlined in the Grade tab (right-click for suggestions).");
    juce::Component::SafePointer<MainComponent> self(this);
    auto opts = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon).withTitle(T("Spell check"))
                    .withMessage(msg).withButton(T("Export anyway"), 1).withButton(T("Check first"), 0).withAssociatedComponent(this);
    juce::AlertWindow::showAsync(opts, [self, go, items](int r) {
        if (self == nullptr) return;
        if (r == 1) go();
        else {
            for (int i = 0; i < self->lib.size(); ++i)
                if (&self->lib.at(i) == items.front()) {
                    for (Item* it : items) if (spell::check(juce::String::fromUTF8(it->comment.c_str()), self->feedbackLang).size() > 0) {
                        for (int k = 0; k < self->lib.size(); ++k) if (&self->lib.at(k) == it) { self->selectFile(k); break; }
                        break;
                    }
                    break;
                }
            self->showPage(Page::Review);
            self->showSideTab(1);
        }
    });
}

void MainComponent::exportMoodle() {
    std::vector<Item*> all;
    for (int i = 0; i < lib.size(); ++i) if (lib.at(i).state == Item::State::Ready) all.push_back(&lib.at(i));
    if (all.empty()) return;
    checkSpellingThen(all, [this] {
        lib.saveDirtyReviews();
        const juce::File start = lib.hasWorksheet() ? lib.worksheetFile().getParentDirectory() : lib.at(0).file.getParentDirectory();
        chooser = std::make_unique<juce::FileChooser>(T("MARK: where should the Moodle export go?"), start);
        juce::Component::SafePointer<MainComponent> self(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [self](const juce::FileChooser& fc) {
            const juce::File dir = fc.getResult();
            if (self == nullptr || !dir.isDirectory()) return;
            const auto r = exportForMoodle(self->lib, self->feedbackInfo(), dir);
            juce::String m = TF("Moodle export: {1} feedback sheets", r.students - r.notReady);
            if (r.worksheetWritten) m << TF(", worksheet with {1} grades", r.graded);
            if (r.notInWorksheet > 0) m << " · "_u << TF("{1} not in the worksheet", r.notInWorksheet);
            if (r.withoutMoodle > 0) m << " · "_u << TF("{1} without a Moodle name", r.withoutMoodle);
            if (r.warning.isNotEmpty()) m << " · "_u << r.warning;
            self->flash = m;
            self->flashUntil = juce::Time::getMillisecondCounterHiRes() + 10000.0;
            self->repaint();
            self->showExportDone(m, r.folder);
        });
    });
}

// ---------------------------------------------------------------------------------------------------------------------
// MARK's temporary files on the system disk: the unpacked Moodle ZIPs (data folder > Sessions)
static juce::File tempFolder() { return appDataFolder().getChildFile("Sessions"); }

juce::int64 MainComponent::tempFilesSize() {
    juce::int64 n = 0;
    for (const auto& e : juce::RangedDirectoryIterator(tempFolder(), true, "*", juce::File::findFiles)) n += e.getFileSize();
    return n;
}

void MainComponent::showExportDone(const juce::String& message, const juce::File& folder) {
    lastExportFolder = folder;
    juce::Component::SafePointer<MainComponent> self(this);
    auto opts = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::NoIcon)
        .withTitle(T("Export finished"))
        .withMessage(message + "\n" + folder.getFullPathName())
       #if JUCE_MAC
        .withButton(T("Show in Finder"), 1)
       #else
        .withButton(T("Show in Explorer"), 1)
       #endif
        .withButton(T("Finish the review ..."), 2)
        .withButton(T("OK"), 0).withAssociatedComponent(this);
    juce::AlertWindow::showAsync(opts, [self, folder](int r) {
        if (self == nullptr) return;
        if (r == 1) folder.revealToUser();
        if (r == 2) self->finishReview();
    });
}

void MainComponent::finishReview() {
    for (int i = 0; i < lib.size(); ++i)
        if (lib.at(i).state == Item::State::Queued || lib.at(i).state == Item::State::Analysing) {
            flash = T("Still analysing. Finish the review when every file is done.");
            flashUntil = juce::Time::getMillisecondCounterHiRes() + 5000.0;
            repaint();
            return;
        }
    const juce::int64 bytes = tempFilesSize();
    juce::String msg = T("The list is emptied. Points, comments and markers stay saved: drop the same files or ZIP again and everything is back.");
    msg << "\n\n" << (bytes > 0 ? TF("Temporary files to delete: {1} (the unpacked Moodle ZIPs). Your ZIP downloads and the exported files stay.", juce::File::descriptionOfSizeInBytes(bytes))
                                : T("There are no temporary files to delete."));
    juce::Component::SafePointer<MainComponent> self(this);
    auto opts = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::NoIcon)
        .withTitle(T("Finish the review"))
        .withMessage(msg)
        .withButton(bytes > 0 ? T("Finish and delete") : T("Finish"), 1)
        .withButton(T("Cancel"), 0).withAssociatedComponent(this);
    juce::AlertWindow::showAsync(opts, [self, bytes](int r) {
        if (self == nullptr || r != 1) return;
        self->player.stop();
        self->lib.saveDirtyReviews();
        std::vector<int> all; for (int i = 0; i < self->lib.size(); ++i) all.push_back(i);
        self->removeFiles(all);
        const bool deleted = !tempFolder().exists() || tempFolder().deleteRecursively();
        self->closeFolio();           // (its folder keeps everything: it can be opened again)
        sessionFile().deleteFile();   // nothing to continue
        self->lastSession = juce::var();   // and no "Continue the last session" button
        self->flash = !deleted ? T("Some temporary files could not be deleted (still open?).")
                    : bytes > 0 ? TF("Review finished. {1} freed on the system disk.", juce::File::descriptionOfSizeInBytes(bytes))
                                : T("Review finished.");
        self->flashUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0;
        self->showPage(Page::Start);
        self->refreshAll();
        self->repaint();
    });
}

void MainComponent::exportFeedbackSheets() {
    auto items = selectedItems();
    if (items.empty()) return;
    checkSpellingThen(items, [this, items] {
        chooser = std::make_unique<juce::FileChooser>(T("MARK: where should the feedback sheets go?"), items[0]->file.getParentDirectory());
        juce::Component::SafePointer<MainComponent> self(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [self, items](const juce::FileChooser& fc) {
            const juce::File dir = fc.getResult();
            if (self == nullptr || !dir.isDirectory()) return;
            const Preset& p = self->lib.presets()[(size_t)self->lib.presetIndex()];
            int n = 0;
            const SheetLayout layout = activeSheetLayout(SheetKind::Feedback);
            juce::String err;
            for (Item* it : items)
                if (writeSheetFiles(dir.getChildFile(feedbackFileName(*it, self->feedbackLang, true, &layout)), feedbackHtml(*it, p, self->feedbackInfo(), &layout), layout, err) > 0) ++n;
            self->flash = TF(n == 1 ? "Saved {1} feedback sheet to {2}" : "Saved {1} feedback sheets to {2}", n, dir.getFileName());
            self->flashUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0;
            self->repaint();
            if (n > 0) self->showExportDone(self->flash, dir);
        });
    });
}

void MainComponent::setStudioMode(bool s) {
    studio = s;
    lib.studioMode = s;
    view.studio = s;
    if (s) showSideTab(0);
    saveSettings();
    showPage(page);
    flash = T(s ? "Studio QC: masters, flags with timecode, markers and QC list" : "Teaching: grades, Moodle and feedback sheets");
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 3000.0;
}

void MainComponent::cycleTheme() {
    setThemeMode(themeMode == ThemeMode::System ? ThemeMode::Dark : themeMode == ThemeMode::Dark ? ThemeMode::Light : ThemeMode::System);
    flash = TF("Look: {1}", T(themeMode == ThemeMode::System ? "System" : themeMode == ThemeMode::Dark ? "Dark" : "Light"));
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
        m.addItem(3, T("Install now"));
       #if JUCE_MAC
        m.addItem(4, T("Show in Finder"));
       #else
        m.addItem(4, T("Show in Explorer"));
       #endif
        m.addSeparator();
    } else {
        m.addItem(1, T("Download and install"), direct && dl != 1);
        m.addItem(2, T("Download only (install later)"), direct && dl != 1);
        m.addSeparator();
    }
    m.addItem(5, TF("Download to: {1} ...", dir.getFileName()), dl != 1);
    m.addItem(6, T("What's new (release page)"));
    juce::Component::SafePointer<MainComponent> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [self, path, dir](int cmd) {
        if (self == nullptr) return;
        if (cmd == 1 || cmd == 2) UpdateCheck::downloadStart(cmd == 1);
        else if (cmd == 3) UpdateCheck::installStart(path);
        else if (cmd == 4) UpdateCheck::reveal(path);
        else if (cmd == 6) UpdateCheck::openPage(self->updUrl);
        else if (cmd == 5) {
            self->chooser = std::make_unique<juce::FileChooser>(T("MARK: choose where updates are downloaded to"), dir);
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
    // Cmd 1 / 2 / 3: Start, Review, Finish
    if (mods.isCommandDown() && !mods.isShiftDown() && !mods.isAltDown()) {
        if (code == '1') { showPage(Page::Start); return true; }
        if (code == '2') { showPage(Page::Review); return true; }
        if (code == '3') { showPage(Page::Finish); return true; }
    }
    // Shift 1 / 2: wave / X-ray view (the shifted characters of US and German keyboards too)
    if (mods.isShiftDown() && !mods.isCommandDown() && !mods.isAltDown() && !mods.isCtrlDown()) {
        if (code == '1' || ch == '!') { viewWave.triggerClick(); return true; }
        if (code == '2' || ch == '@' || ch == '"') { viewXray.triggerClick(); return true; }
    }
    // Ctrl 9 (on the Mac the Control key): the picture window
    if (mods.isCtrlDown() && (code == '9' || ch == '9')) { showPicture(!(pictureWin && pictureWin->isVisible())); return true; }
    if (mods.isCtrlDown() && (code == '0' || ch == '0')) { setFocus(!focusBtn.getToggleState()); return true; }
    if (mods.isCommandDown()) {
        if (code == 'O') { chooseFiles(); return true; }
        if (code == 'E') { exportMarkers(); return true; }
        if (code == 'C') { copyFindings(); return true; }
        if (code == ',' || ch == ',') { openSettings(); return true; }
        if (code == '=' || code == '+' || ch == '+' || code == juce::KeyPress::numberPadAdd) { setUiScale(uiScale + 0.25f); return true; }
        if (code == '-' || ch == '-' || code == juce::KeyPress::numberPadSubtract) { setUiScale(uiScale - 0.25f); return true; }
        if (code == '0') { setUiScale(1.0f); return true; }
        return false;
    }
    if (mods.isAltDown()) {
        // Option 1 / 2 / 3: the QC verdict (approved, notes, correction); again: back to MARK's suggestion
        if (!studio && (code == '1' || code == '2' || code == '3')) { grade.setVerdict(code - '1'); flashVerdict(); return true; }
        if (code == ']' || ch == ']') { view.setColormap(view.getColormap() + 1); saveSettings(); flash = TF("Colours: {1}", T(Viewer::colormapNames()[view.getColormap()])); flashUntil = juce::Time::getMillisecondCounterHiRes() + 2000.0; return true; }
        if (code == '[' || ch == '[') { view.setColormap(view.getColormap() - 1); saveSettings(); flash = TF("Colours: {1}", T(Viewer::colormapNames()[view.getColormap()])); flashUntil = juce::Time::getMillisecondCounterHiRes() + 2000.0; return true; }
        if (code == '+' || code == '=' || code == juce::KeyPress::numberPadAdd) { view.zoomHeight(1.4); return true; }
        if (code == '-' || code == juce::KeyPress::numberPadSubtract) { view.zoomHeight(1.0 / 1.4); return true; }
    }
    if (tourAt >= 0 && (code == juce::KeyPress::spaceKey || code == juce::KeyPress::escapeKey)) { stopTour(true); return true; }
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
    if (lc == 'n' && mods.isShiftDown()) { playVoiceNote(); return true; }   // listen to the selected marker's note
    if (lc == 'n') { toggleVoiceNote(); return true; }   // a voice note at the marker; N again: stop
    if (lc == 'd') { toggleDictation(); return true; }   // dictate the feedback; D again: write it down
    if (lc == 'a' && mods.isShiftDown()) { chooseReference(); return true; }   // another reference mix
    if (lc == 'a') { toggleReference(); return true; }                         // submission / reference
    if (lc == 'l') { if (tourAt >= 0) stopTour(true); else startTour(); return true; }   // the problem spots
    if (lc == 'm') { addMarkerAtPlayhead(); return true; }
    if (lc == 'i') { toggleIgnore(); return true; }
    if (lc == 'e') { if (markers.selectedId() >= 0) markers.edit(markers.selectedId()); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) {
        // in the file list: the selected files go off the list; elsewhere: the selected marker
        auto* f = juce::Component::getCurrentlyFocusedComponent();
        if (f && (f == &work || work.isParentOf(f))) { removeFiles(work.selectedRows()); return true; }
        deleteMarker(); return true;
    }
    if (lc == 'f') { showSideTab(0); return true; }
    if (lc == 'g' && !studio) { showSideTab(1); return true; }
    // V / P: the REAPER project's volume / pan envelopes (the selected track's, else all)
    if ((lc == 'v' || lc == 'p') && project.isVisible() && project.handleKey(k)) return true;
    if (lc == 's' && !mods.isCommandDown()) { stereoBtn.triggerClick(); return true; }
    if (lc == 'w' && !mods.isCommandDown()) { seek(0.0); return true; }   // to the start, like Home
    if (lc == 'z' && !mods.isCommandDown() && page == Page::Review) {   // zoom the panel under the mouse; Z again: back
        toggleZoom(zoomed >= 0 ? zoomed : panelUnderMouse());
        return true;
    }
    if (ch == ',') { jumpFinding(-1); return true; }
    if (ch == '.') { jumpFinding(1); return true; }
    if (code == juce::KeyPress::downKey && mods.isShiftDown()) { nextToReview(); return true; }   // the next file not reviewed yet
    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) { stepFile(code == juce::KeyPress::upKey ? -1 : 1); return true; }
    // a digit: the points (the Grade tab opens, the digit is the first one typed)
    if (!studio && ch >= '0' && ch <= '9' && !mods.isAnyModifierKeyDown()) {
        showSideTab(1);
        if (grade.startPoints(ch)) return true;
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
    addFiles(fs);
}

// ---- the session: saved every two seconds (only when it changed), offered again at the next start ----
juce::File MainComponent::sessionFile() { return appDataFolder().getChildFile("last_session.json"); }

void MainComponent::saveSession() {
    auto* o = new juce::DynamicObject();
    juce::Array<juce::var> files;
    for (int i = 0; i < lib.size(); ++i) {
        const Item& it = lib.at(i);
        if (it.parts.isEmpty()) files.add(it.file.getFullPathName());
        else for (const auto& f : it.parts) files.add(f.getFullPathName());   // a split set: all its files
    }
    o->setProperty("files", files);
    if (lib.hasWorksheet()) o->setProperty("worksheet", lib.worksheetFile().getFullPathName());
    if (const Item* it = const_cast<Library&>(lib).current()) o->setProperty("selected", it->file.getFullPathName());
    o->setProperty("sortMode", lib.sortMode());
    o->setProperty("preset", juce::String(lib.presets()[(size_t)lib.presetIndex()].name));
    if (folioDir != juce::File()) o->setProperty("folio", folioDir.getFullPathName());
    const juce::var session(o);   // (holds the object: a var made from it and dropped would delete it)
    saveFolio(session);
    const juce::String json = juce::JSON::toString(session, true);
    if (json == lastSessionJson) return;
    lastSessionJson = json;
    if (lib.size() == 0) return;   // an empty list keeps the last session for "Resume"
    // the time it was saved, for the button
    juce::var withTime = juce::JSON::parse(json);   // (held here: the object lives as long as this var)
    if (auto* o2 = withTime.getDynamicObject()) o2->setProperty("saved", juce::Time::getCurrentTime().toISO8601(true));
    sessionFile().replaceWithText(juce::JSON::toString(withTime));
}

void MainComponent::resumeSession() {
    if (!lastSession.isObject()) return;
    const juce::var s = lastSession;
    lastSession = juce::var();
    if (s.hasProperty("folio") && isFolio(juce::File(s["folio"].toString()))) { openFolio(juce::File(s["folio"].toString())); return; }
    juce::Array<juce::File> files;
    if (auto* a = s["files"].getArray()) for (auto& f : *a) if (juce::File(f.toString()).existsAsFile()) files.add(juce::File(f.toString()));
    if (s.hasProperty("worksheet") && juce::File(s["worksheet"].toString()).existsAsFile()) files.add(juce::File(s["worksheet"].toString()));
    // the preset of that session (by name), else the quick selection
    for (int i = 0; i < (int)lib.presets().size(); ++i)
        if (juce::String(lib.presets()[(size_t)i].name) == s["preset"].toString()) lib.setPreset(i);
    lib.setSortMode((int)s["sortMode"]);
    addFiles(files);
    const juce::String sel = s["selected"].toString();
    for (int i = 0; i < lib.size(); ++i) if (lib.at(i).file.getFullPathName() == sel) { selectFile(i); break; }
    quickSetup.refresh();
}

// ---------------------------------------------------------------------------------------------------------------------
// The grading folder: <folder>/MARK grading folder.json (the list, this exercise's settings and criteria, the progress)
// and <folder>/Reviews (one review per file, the voice notes in Reviews/Notes). The submissions stay where they are.
void MainComponent::saveFolio(const juce::var& session) {
    if (folioDir == juce::File()) return;
    auto* o = new juce::DynamicObject();
    o->setProperty("name", folioDir.getFileName());
    for (auto& e : session.getDynamicObject()->getProperties()) if (e.name.toString() != "folio") o->setProperty(e.name, e.value);
    // files that were not found when the folder was opened stay in its list (an unplugged disk is no reason to forget them)
    if (!folioMissing.isEmpty()) {
        juce::Array<juce::var> fs;
        if (auto* a = o->getProperty("files").getArray()) fs = *a;
        for (auto& m : folioMissing) if (!juce::File(m).existsAsFile() && !fs.contains(m)) fs.add(m);
        o->setProperty("files", fs);
    }
    // this exercise's settings and criteria: its own copy
    o->setProperty("settings", presetToVar(lib.presets()[(size_t)lib.presetIndex()]));
    int reviewed = 0;
    for (int i = 0; i < lib.size(); ++i) if (lib.at(i).reviewed) ++reviewed;
    o->setProperty("count", lib.size());
    o->setProperty("reviewed", reviewed);
    const juce::String json = juce::JSON::toString(juce::var(o));
    if (json == folioJsonSaved) return;
    folioJsonSaved = json;
    juce::var withTime = juce::JSON::parse(json);
    if (auto* o2 = withTime.getDynamicObject()) o2->setProperty("saved", juce::Time::getCurrentTime().toISO8601(true));
    folioFile(folioDir).replaceWithText(juce::JSON::toString(withTime, true));
}

juce::StringArray MainComponent::recentFolios() const {
    juce::StringArray out;
    for (const auto& p : juce::StringArray::fromLines(const_cast<juce::ApplicationProperties&>(settings).getUserSettings()->getValue("recentFolios")))
        if (p.isNotEmpty() && isFolio(juce::File(p)) && !out.contains(p)) out.add(p);
    return out;
}

void MainComponent::rememberFolio(const juce::File& dir) {
    auto r = recentFolios();
    r.removeString(dir.getFullPathName());
    r.insert(0, dir.getFullPathName());
    while (r.size() > 12) r.remove(r.size() - 1);
    settings.getUserSettings()->setValue("recentFolios", r.joinIntoString("\n"));
    settings.saveIfNeeded();
}

void MainComponent::updateFolioButtons() {
    const bool start = page == Page::Start && !studio;
    const auto r = recentFolios();
    // "Continue: Ex 3 Foley · 14 of 22" (the one worked on last, when it is not the one open now)
    const bool cont = start && !r.isEmpty() && juce::File(r[0]) != folioDir && lib.size() == 0;
    if (cont) {
        const juce::var v = juce::JSON::parse(folioFile(juce::File(r[0])));
        const int n = (int)v["count"], done = (int)v["reviewed"];
        folioContinueBtn.setButtonText(n > 0 ? TF("Continue: {1} · {2} of {3} reviewed", juce::File(r[0]).getFileName(), done, n)
                                             : TF("Continue: {1}", juce::File(r[0]).getFileName()));
    }
    folioContinueBtn.setVisible(cont);
    folioMoreBtn.setVisible(cont && r.size() > 1);
    folioNewBtn.setVisible(start && folioDir == juce::File() && !resumeBtn.isVisible());
    folioOpenBtn.setVisible(start);
    folioNewBtn.setButtonText(lib.size() > 0 ? T("Save as grading folder ...") : T("New grading folder ..."));
    folioOpenBtn.setButtonText(T("Open a grading folder ..."));
    folioMoreBtn.setButtonText(T("More ..."));
}

void MainComponent::newFolio() {
    chooser = std::make_unique<juce::FileChooser>(T("MARK: name and place of the new grading folder"),
                                                  juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(T("Exercise")), "");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectDirectories, [this](const juce::FileChooser& fc) {
        const juce::File dir = fc.getResult();
        if (dir == juce::File()) return;
        if (isFolio(dir)) { openFolio(dir); return; }   // that one exists: open it
        if (dir.existsAsFile() || (dir.isDirectory() && dir.getNumberOfChildFiles(juce::File::findFilesAndDirectories) > 0)) {
            flash = T("There is something there already. Choose a new name for the grading folder.");
            flashUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0;
            repaint();
            return;
        }
        if (!dir.createDirectory()) { flash = T("The folder could not be made there."); flashUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0; repaint(); return; }
        makeFolio(dir);
    });
}

void MainComponent::makeFolio(const juce::File& dir) {
    dir.createDirectory();
    // the files in the list come along: their reviews are copied into the folder
    lib.copyReviewsTo(dir.getChildFile("Reviews"));
    folioDir = dir;
    folioJsonSaved = {};
    lastSessionJson = {};
    saveSession();
    if (!isFolio(dir)) saveFolio(juce::var(new juce::DynamicObject()));   // an empty list: the folder all the same
    rememberFolio(dir);
    gradeBasePreset = -1;   // the grading as it is now is the start
    flash = TF("Grading folder made: {1}", dir.getFullPathName());
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0;
    showPage(page);
    resized(); repaint();
}

void MainComponent::chooseFolio() {
    chooser = std::make_unique<juce::FileChooser>(T("MARK: open a grading folder"), juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc) {
        juce::File f = fc.getResult();
        if (f.existsAsFile()) f = f.getParentDirectory();   // the json inside chosen
        if (f == juce::File()) return;
        if (!isFolio(f)) { flash = T("That is not a grading folder of MARK."); flashUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0; repaint(); return; }
        openFolio(f);
    });
}

void MainComponent::closeFolio() {
    folioDir = juce::File();
    folioMissing.clear();
    folioJsonSaved = {};
    lib.setReviewsFolder(juce::File());
    gradeBasePreset = -1;
}

void MainComponent::openFolio(const juce::File& dir) {
    const juce::var v = juce::JSON::parse(folioFile(dir));
    if (!v.isObject()) { flash = T("That is not a grading folder of MARK."); flashUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0; repaint(); return; }
    // what is open now is saved and goes off the list (its reviews stay where they are)
    player.stop();
    lib.saveDirtyReviews();
    saveSession();
    std::vector<int> all; for (int i = 0; i < lib.size(); ++i) all.push_back(i);
    removeFiles(all);
    closeFolio();
    folioDir = dir;
    lib.setReviewsFolder(dir.getChildFile("Reviews"));
    // this exercise's own settings and criteria: in the quick selection (the Start page shows them, changes stay here)
    if (v["settings"].isObject()) {
        auto ps = lib.presets();
        const int q = lib.quickIndex();
        Preset p = presetFromVar(v["settings"]);
        p.name = ps[(size_t)q].name;
        p.quick = true;
        p.quickVersion = ps[(size_t)q].quickVersion;
        p.folder.clear();
        ps[(size_t)q] = p;
        savePresets(ps);
        lib.setPresets(ps, q);
    }
    lib.setSortMode((int)v["sortMode"]);
    juce::Array<juce::File> files;
    int missing = 0;
    if (auto* a = v["files"].getArray())
        for (auto& f : *a) { const juce::File x(f.toString()); if (x.existsAsFile()) files.add(x); else { ++missing; folioMissing.add(f.toString()); } }
    if (v.hasProperty("worksheet") && juce::File(v["worksheet"].toString()).existsAsFile()) files.add(juce::File(v["worksheet"].toString()));
    rememberFolio(dir);
    folioJsonSaved = {};
    gradeBasePreset = -1;   // the grading as it was saved is the start
    if (!files.isEmpty()) addFiles(files);
    const juce::String sel = v["selected"].toString();
    for (int i = 0; i < lib.size(); ++i) if (lib.at(i).file.getFullPathName() == sel) { selectFile(i); break; }
    quickSetup.refresh();
    flash = missing > 0 ? TF("{1} opened. {2} files were not found where they were (moved or deleted?).", dir.getFileName(), missing)
                        : TF("{1} opened.", dir.getFileName());
    flashUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0;
    if (files.isEmpty()) showPage(Page::Start);
    refreshAll();
    resized(); repaint();
}

// ---------------------------------------------------------------------------------------------------------------------
// Points changed after grading: the maximum (or a criterion's points) is watched; when it has not changed for a
// second and files have points Bernd gave by hand, MARK asks whether they are scaled along.
static juce::String gradingKey(const Grading& g) {
    juce::String k; k << (int)g.mode << "|" << g.pointsMax;
    for (const auto& c : g.criteria) k << "|" << c.id << "=" << c.maxPoints;
    return k;
}

void MainComponent::watchGrading() {
    if (gradeAsking || studio) return;
    const int pi = lib.presetIndex();
    const Grading& g = lib.presets()[(size_t)pi].grading;
    const juce::String key = gradingKey(g);
    if (pi != gradeBasePreset) {   // another preset or folder: that is the start, nothing to ask
        gradeBase = g; gradeBaseKey = gradeSeenKey = key; gradeBasePreset = pi; gradeChangedAt = 0.0;
        return;
    }
    if (key == gradeBaseKey) { gradeSeenKey = key; gradeChangedAt = 0.0; return; }
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (key != gradeSeenKey) { gradeSeenKey = key; gradeChangedAt = now; return; }   // still typing
    if (now - gradeChangedAt < 1200.0) return;
    // a mode switch (grade <-> points) is no change of the points
    if (g.mode != gradeBase.mode || lib.handPointsTouched(gradeBase, g) == 0) { gradeBase = g; gradeBaseKey = key; return; }
    askRescale(gradeBase, g);
}

void MainComponent::askRescale(const Grading& from, const Grading& to) {
    gradeAsking = true;
    const int n = lib.handPointsTouched(from, to);
    juce::String what;
    if (from.pointsMax != to.pointsMax && to.mode == Grading::Mode::Points)
        what = TF("The maximum changed from {1} to {2} points.", juce::String(formatNumber(from.pointsMax)), juce::String(formatNumber(to.pointsMax)));
    else
        what = T("The points of a criterion changed.");
    juce::String msg;
    msg << what << "\n" << TF(n == 1 ? "{1} file has points you gave by hand." : "{1} files have points you gave by hand.", n) << "\n\n";
    // a preview: up to six files, before and after
    int shown = 0;
    for (int i = 0; i < lib.size() && shown < 6; ++i) {
        const Item& it = lib.at(i);
        bool t = false;
        const ReviewInput after = rescaledInput(it.input, from, to, &t);
        if (!t) continue;
        ReviewInput before = it.input; alignPoints(from, before);
        const Result r0 = mark::computeResult(from, lib.scale(), it.checks, it.qc(), before);
        const Result r1 = mark::computeResult(to, lib.scale(), it.checks, it.qc(), after);
        auto res = [](const Result& r, const Grading& g) {
            return g.mode == Grading::Mode::Points ? juce::String(formatNumber(r.exercisePoints)) + " / " + juce::String(formatNumber(g.pointsMax))
                                                  : juce::String(formatNumber(r.percent)) + " %";
        };
        msg << it.displayName() << ":   " << res(r0, from) << "  ->  " << res(r1, to) << "\n";
        ++shown;
    }
    if (n > shown) msg << TF("... and {1} more", n - shown) << "\n";
    const bool pass = to.mode == Grading::Mode::Points && from.pointsMax != to.pointsMax;
    const double newPass = rescaledPassPoints(from, to);
    if (pass && newPass != to.passPoints)
        msg << "\n" << TF("Passed from: {1} -> {2} points", juce::String(formatNumber(to.passPoints)), juce::String(formatNumber(newPass)));
    msg << "\n\n" << T("Everything stays correctable by hand.");
    juce::Component::SafePointer<MainComponent> self(this);
    auto opts = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::NoIcon)
        .withTitle(T("Points changed after grading"))
        .withMessage(msg)
        .withButton(T("Scale along"), 1)
        .withButton(T("Keep as they are"), 2)
        .withButton(T("Undo the change"), 3)
        .withAssociatedComponent(this);
    juce::AlertWindow::showAsync(opts, [self, from, to, pass, newPass](int r) {
        if (self == nullptr) return;
        self->gradeAsking = false;
        const int pi = self->lib.presetIndex();
        if (r == 1) {
            self->lib.rescaleHandPoints(from, to);
            if (pass && newPass != to.passPoints) {
                auto ps = self->lib.presets();
                ps[(size_t)pi].grading.passPoints = newPass;
                savePresets(ps);
                self->lib.setPresets(ps, pi);
            }
        } else if (r == 3 || r == 0) {   // back to the points as they were (closing the window too: nothing changes)
            auto ps = self->lib.presets();
            ps[(size_t)pi].grading = from;
            savePresets(ps);
            self->lib.setPresets(ps, pi);
        }
        const Grading& g = self->lib.presets()[(size_t)pi].grading;
        self->gradeBase = g; self->gradeBaseKey = self->gradeSeenKey = gradingKey(g); self->gradeBasePreset = pi;
        self->quickSetup.refresh();
        if (self->criteriaWin && self->criteriaWin->isVisible()) self->criteriaWin->reload();
        self->saveSettings();
        self->refreshAll();
        self->repaint();
    });
}

void MainComponent::addFiles(const juce::Array<juce::File>& files) {
    lib.add(files);
    if (lib.lastAddMessage.isNotEmpty()) { flash = lib.lastAddMessage; flashUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0; }
    if (lib.size() > 0) showPage(Page::Review); else repaint();
}

// ---------------------------------------------------------------------------------------------------------------------
juce::StringArray MainComponent::getMenuBarNames() { return { T("File"), T("View"), T("Help") }; }

juce::PopupMenu MainComponent::getMenuForIndex(int index, const juce::String&) {
    juce::PopupMenu m;
    const bool have = cur() && cur()->state == Item::State::Ready;
    if (index == 0) {
        m.addItem(1, T("Open files ...  (Cmd O)"));
        m.addItem(90, T("New grading folder ..."));
        m.addItem(91, T("Open a grading folder ..."));
        m.addItem(2, T("Export REAPER markers ...  (Cmd E)"), have);
        m.addItem(3, T("Copy findings  (Cmd C)"), have);
        m.addSeparator();
        m.addItem(4, T("Export for Moodle ..."), lib.size() > 0);
        m.addItem(5, T("Feedback sheets ..."), have);
        m.addSeparator();
       #if JUCE_MAC
        m.addItem(6, T("Show the last export in Finder"), lastExportFolder.isDirectory());
       #else
        m.addItem(6, T("Show the last export in Explorer"), lastExportFolder.isDirectory());
       #endif
        m.addItem(7, T("Finish the review ..."), lib.size() > 0 || tempFilesSize() > 0);
       #if !JUCE_MAC
        m.addSeparator();
        m.addItem(60, T("Settings ...  (Ctrl ,)"));
       #endif
    } else if (index == 1) {
        m.addItem(10, T("Wave view"), true, view.getMode() == Viewer::Mode::Wave);
        m.addItem(11, T("X-ray view"), true, view.getMode() == Viewer::Mode::Xray);
        juce::PopupMenu cm;
        for (int i = 0; i < 5; ++i) cm.addItem(20 + i, T(Viewer::colormapNames()[i]), true, view.getColormap() == i);
        m.addSubMenu(T("X-ray colours"), cm);
        juce::PopupMenu sm;
        for (int i = 0; i < 5; ++i) sm.addItem(50 + i, juce::String(100 + 25 * i) + " %", true, std::abs(uiScale - (1.0f + 0.25f * (float)i)) < 0.01f);
        m.addSubMenu(T("Interface size  (Cmd + / Cmd -)"), sm);
        m.addSeparator();
        m.addItem(30, T("Look: System"), true, themeMode == ThemeMode::System);
        m.addItem(31, T("Look: Dark"), true, themeMode == ThemeMode::Dark);
        m.addItem(32, T("Look: Light"), true, themeMode == ThemeMode::Light);
    } else {
        m.addItem(40, T("Keyboard shortcuts  (?)"));
        m.addItem(41, "dmajorsound.com");
    }
    return m;
}

void MainComponent::menuItemSelected(int id, int) {
    switch (id) {
        case 1: chooseFiles(); break;
        case 2: exportMarkers(); break;
        case 3: copyFindings(); break;
        case 4: exportMoodle(); break;
        case 5: exportFeedbackSheets(); break;
        case 6: if (lastExportFolder.isDirectory()) lastExportFolder.revealToUser(); break;
        case 7: finishReview(); break;
        case 90: newFolio(); break;
        case 91: chooseFolio(); break;
        case 60: openSettings(); break;
        case 10: viewWave.triggerClick(); break;
        case 11: viewXray.triggerClick(); break;
        case 30: setThemeMode(ThemeMode::System); break;
        case 31: setThemeMode(ThemeMode::Dark); break;
        case 32: setThemeMode(ThemeMode::Light); break;
        case 40: showShortcuts(true); break;
        case 41: juce::URL("https://dmajorsound.com").launchInDefaultBrowser(); break;
        default:
            if (id >= 20 && id < 25) { view.setColormap(id - 20); saveSettings(); }
            if (id >= 50 && id < 55) setUiScale(1.0f + 0.25f * (float)(id - 50));
            break;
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
    focusBtn.setBounds(header.removeFromRight(76));
    header.removeFromRight(10);
    tabFinish.setBounds(header.removeFromRight(84));
    tabReview.setBounds(header.removeFromRight(84));
    tabStart.setBounds(header.removeFromRight(84));
    header.removeFromRight(12);
    // the preset name gets what is left between the title and the view switch (drawn in paint)
    const int ctx = std::min(300, std::max(0, header.getWidth() - 172 - 22 - 94 - 88 - 204));   // 204: the listening level and the dims
    header.removeFromLeft(12 + ctx + 10);
    viewWave.setBounds(header.removeFromLeft(76));
    viewXray.setBounds(header.removeFromLeft(76));
    header.removeFromLeft(10);
    pictureBtn.setBounds(header.removeFromLeft(84));
    header.removeFromLeft(4);
    stereoBtn.setBounds(header.removeFromLeft(84));
    // the listening level and the two dims, where there is room
    header.removeFromLeft(10);
    const bool room = header.getWidth() >= 96 + 4 + 44 + 2 + 44;
    monitor.setBounds(room ? header.removeFromLeft(std::min(140, header.getWidth() - 94)).reduced(0, 6) : juce::Rectangle<int>());
    header.removeFromLeft(4);
    dim1.setBounds(room ? header.removeFromLeft(44) : juce::Rectangle<int>());
    header.removeFromLeft(2);
    dim2.setBounds(room ? header.removeFromLeft(44) : juce::Rectangle<int>());

    auto body = r.reduced(10);
    // the fold / zoom parts are only on the Review page (laid out below)
    for (int i = 0; i < kPanels; ++i) { strips[i].setVisible(false); tools[i].setVisible(false); }
    meterDivider.setVisible(false);
    if (page == Page::Review) {
        // transport: time left; previous file, Prev / Play / Next marker, next file in the middle; Marker / Ignore and
        // zoom right. Narrow: the marker buttons show only their icons; Marker and Ignore always stay.
        auto layoutTransport = [&](juce::Rectangle<int> tr) {
            const bool compact = tr.getWidth() < 700;
            const int fw = 36, pw = compact ? 36 : 84, plw = compact ? 92 : 100;
            prev.setButtonText(compact ? juce::String() : T("Prev"));
            next.setButtonText(compact ? juce::String() : T("Next"));
            auto centre = tr.withSizeKeepingCentre(fw + 6 + pw + 6 + plw + 6 + pw + 6 + fw, 32);
            prevFile.setBounds(centre.removeFromLeft(fw)); centre.removeFromLeft(6);
            prev.setBounds(centre.removeFromLeft(pw)); centre.removeFromLeft(6);
            playBtn.setBounds(centre.removeFromLeft(plw)); centre.removeFromLeft(6);
            next.setBounds(centre.removeFromLeft(pw)); centre.removeFromLeft(6);
            nextFile.setBounds(centre.removeFromLeft(fw));
            timeDisplay.setBounds(tr.withRight(prevFile.getX() - 8));
            auto rt = tr.withTrimmedLeft(nextFile.getRight() - tr.getX() + 10);
            const int mw = compact ? 74 : 84, iw = compact ? 68 : 78;
            const bool roomMarkers = rt.getWidth() >= mw + 6 + iw;
            const bool roomZoom = rt.getWidth() >= mw + 6 + iw + 10 + 72;
            if (roomMarkers) { ignore.setBounds(rt.removeFromRight(iw)); rt.removeFromRight(6); addMarker.setBounds(rt.removeFromRight(mw)); rt.removeFromRight(10); }
            if (roomZoom) { zoomIn.setBounds(rt.removeFromRight(36)); zoomOut.setBounds(rt.removeFromRight(36)); }
            ignore.setVisible(roomMarkers); addMarker.setVisible(roomMarkers);
            zoomIn.setVisible(roomZoom); zoomOut.setVisible(roomZoom);
        };
        const bool focus = focusBtn.getToggleState();
        const bool proj = showsProject();
        // first everything off; what is shown is switched on below
        for (juce::Component* c : { (juce::Component*)&work, (juce::Component*)&right, (juce::Component*)&markers, (juce::Component*)&meters,
                                    (juce::Component*)&project, (juce::Component*)&workDivider, (juce::Component*)&findDivider,
                                    (juce::Component*)&markerDivider, (juce::Component*)&projectDivider })
            c->setVisible(false);
        for (juce::Component* c : { (juce::Component*)&view, (juce::Component*)&prev, (juce::Component*)&prevFile, (juce::Component*)&nextFile,
                                    (juce::Component*)&timeDisplay, (juce::Component*)&playBtn, (juce::Component*)&next, (juce::Component*)&zoomOut,
                                    (juce::Component*)&zoomIn, (juce::Component*)&addMarker, (juce::Component*)&ignore })
            c->setVisible(true);
        // the fold / zoom buttons at the top right of a panel (inside its title bar)
        auto placeTools = [&](int id, juce::Rectangle<int> panel) {
            tools[id].zoomedState = zoomed == id;
            tools[id].setBounds(panel.getRight() - 52, panel.getY() + 6, 44, 22);
            tools[id].setVisible(true);
            tools[id].toFront(false);
        };
        auto strip = [&](int id, juce::Rectangle<int> b) { strips[id].setBounds(b); strips[id].setVisible(true); };
        if (zoomed >= 0 && !(zoomed == pProject && !proj) && !(zoomed == pMeters && focus)) {
            // ---- one panel over the whole window under the header (the waveform keeps its transport) ----
            juce::Component* c = panelComponent(zoomed);
            auto area = body;
            if (zoomed == pView) {
                auto tr = area.removeFromBottom(32);
                area.removeFromBottom(10);
                layoutTransport(tr);
            } else {
                for (juce::Component* t : { (juce::Component*)&prev, (juce::Component*)&prevFile, (juce::Component*)&nextFile, (juce::Component*)&timeDisplay,
                                            (juce::Component*)&playBtn, (juce::Component*)&next, (juce::Component*)&zoomOut, (juce::Component*)&zoomIn,
                                            (juce::Component*)&addMarker, (juce::Component*)&ignore, (juce::Component*)&view })
                    t->setVisible(false);
            }
            c->setBounds(area);
            c->setVisible(true);
            if (zoomed != pView) placeTools(zoomed, area);
            if (shortcuts) shortcuts->setBounds(getLocalBounds());
            return;
        }
        zoomed = -1;
        // column widths: dragged by the user (the gaps are handles), kept so the middle has at least 520 px
        const int minMid = 610;
        workW = juce::jlimit(170, 460, workW);
        findW = juce::jlimit(280, 520, findW);
        const int stripW = 30;
        int wW = collapsed[pWork] ? stripW : workW, fW = collapsed[pRight] ? stripW : findW;
        int over = wW + fW + 20 + minMid - body.getWidth();
        if (over > 0 && !collapsed[pRight]) { const int cutF = std::min(over / 2 + over % 2, fW - 280); fW -= cutF; over -= cutF; }
        if (over > 0 && !collapsed[pWork]) wW -= std::min(over, wW - 170);
        if (collapsed[pWork]) { strip(pWork, body.removeFromLeft(stripW)); body.removeFromLeft(10); }
        else {
            work.setBounds(body.removeFromLeft(wW)); work.setVisible(true);
            workDivider.setBounds(body.removeFromLeft(10)); workDivider.setVisible(true);
            placeTools(pWork, work.getBounds());
        }
        if (collapsed[pRight]) { strip(pRight, body.removeFromRight(stripW)); body.removeFromRight(10); }
        else {
            right.setBounds(body.removeFromRight(fW)); right.setVisible(true);
            findDivider.setBounds(body.removeFromRight(10)); findDivider.setVisible(true);
            placeTools(pRight, right.getBounds());
        }
        auto mid = body;
        // marker list height: dragged by the user; the viewer keeps at least 260 px
        if (collapsed[pMarkers]) { strip(pMarkers, mid.removeFromBottom(34)); mid.removeFromBottom(10); }
        else {
            const int mh = juce::jlimit(90, std::max(90, mid.getHeight() - 42 - 260 - 20), markersH);   // markersH stays as dragged
            markers.setBounds(mid.removeFromBottom(mh)); markers.setVisible(true);
            markerDivider.setBounds(mid.removeFromBottom(10)); markerDivider.setVisible(true);
            placeTools(pMarkers, markers.getBounds());
        }
        auto tr = mid.removeFromBottom(32);
        mid.removeFromBottom(10);
        // the REAPER project (if the file has one) between the viewer and the transport, on the viewer's time axis
        juce::Rectangle<int> projR;
        bool projOpen = false;
        if (proj) {
            if (collapsed[pProject]) { strip(pProject, mid.removeFromBottom(34)); mid.removeFromBottom(10); }
            else {
                // the dragged height, fitted to the window (kept as dragged: a small window does not shrink it for good)
                const int ph = juce::jlimit(90, std::max(90, mid.getHeight() - 240 - 10), projectH);
                projR = mid.removeFromBottom(ph);
                projectDivider.setBounds(mid.removeFromBottom(10)); projectDivider.setVisible(true);
                projOpen = true;
            }
        }
        const int leftX = mid.getX();
        if (!focus) {
            if (collapsed[pMeters]) { strip(pMeters, mid.removeFromLeft(stripW)); mid.removeFromLeft(8); }
            else {
                const int want = metersW > 0 ? juce::jlimit(90, 520, metersW) : meters.preferredWidth(mid.getHeight());
                meters.setBounds(mid.removeFromLeft(std::min(want, mid.getWidth() - 300))); meters.setVisible(true);
                meterDivider.setBounds(mid.removeFromLeft(8)); meterDivider.setVisible(true);
                placeTools(pMeters, meters.getBounds().withTrimmedTop(-2));
            }
        }
        view.setBounds(mid);
        if (projOpen) {
            project.toolsInset = 52;   // its header leaves room for the fold / zoom buttons
            project.setBounds(projR.withLeft(leftX));   // under the meters too: room for the track headers
            project.setVisible(true);
            placeTools(pProject, project.getBounds());
        }
        layoutTransport(tr);
    } else if (page == Page::Start) {
        auto card = startCard(body);
        chooseBtn.setBounds(card.getCentreX() - 80, card.getY() + 196, 160, 32);
        quickSetup.setBounds(card.getX() + 20, card.getY() + 18 + 222 + 18, card.getWidth() - 40, quickSetup.preferredHeight());
        auto modes = juce::Rectangle<int>(card.getCentreX() - 130, card.getY() - 50, 260, 34);
        modeTeach.setBounds(modes.removeFromLeft(130));
        modeStudio.setBounds(modes);
        startPreset.setBounds(card.getX() + 150, card.getBottom() - 52, card.getWidth() - 174, 30);
        // under the card, one row: the last session, the grading folders, renaming (never wider than the page)
        {
            juce::Array<juce::TextButton*> row;
            for (auto* b : { &resumeBtn, &folioContinueBtn, &folioMoreBtn, &renameBtn, &folioNewBtn, &folioOpenBtn }) if (b->isVisible()) row.add(b);
            auto tw = [](const juce::TextButton* b) { return juce::GlyphArrangement::getStringWidthInt(uiFont(12.0f, true), b->getButtonText()) + 22; };
            const int gap = 6;
            int w = gap * std::max(0, row.size() - 1);
            for (auto* b : row) w += tw(b);
            const int avail = body.getWidth() - 40;
            const int room = std::min(w, avail) - gap * std::max(0, row.size() - 1);
            int x = card.getCentreX() - std::min(w, avail) / 2;
            for (auto* b : row) {
                const int bw = w > avail ? tw(b) * room / (w - gap * std::max(0, row.size() - 1)) : tw(b);
                b->setBounds(x, card.getBottom() + 18, bw, 28);
                x += bw + gap;
            }
        }
    } else {
        auto b = body.reduced(20, 10);
        if (!studio) {
            auto moodleCard = b.removeFromTop(150);
            b.removeFromTop(14);
            moodleBtn.setBounds(moodleCard.getX() + 20, moodleCard.getY() + 98, 236, 34);
            sheetsBtn.setBounds(moodleCard.getX() + 266, moodleCard.getY() + 98, 200, 34);
        }
        auto card = b.removeFromTop(150);
        auto row = juce::Rectangle<int>(card.getX() + 20, card.getY() + 98, card.getWidth() - 40, 34);
        exportBtn.setBounds(row.removeFromLeft(236)); row.removeFromLeft(10);
        qcListBtn.setBounds(row.removeFromLeft(180)); row.removeFromLeft(10);
        reportBtn.setBounds(row.removeFromLeft(170)); row.removeFromLeft(10);
        copyBtn.setBounds(row.removeFromLeft(150)); row.removeFromLeft(10);
        selectAllBtn.setBounds(row.removeFromRight(120));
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
            const juce::String pn = T(lib.presets()[(size_t)lib.presetIndex()].name);
            g.drawText(folioDir != juce::File() ? folioDir.getFileName() + "  ·  "_u + pn : pn, x0, 0, x1 - x0, 48, juce::Justification::centredLeft, true);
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
        const juce::String t = updatePhase == 1 ? TF("{1} is out", v)
                             : updatePhase == 2 ? TF("Downloading {1} ...", v) + " " + (prog >= 0 ? juce::String((int)(prog * 100)) + "%" : juce::String())
                             : updatePhase == 3 ? TF("{1} downloaded", v) : T("Download failed");
        const int uw = juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f), t) + 14;
        updateArea = in.removeFromRight(uw);
        const bool on = std::fmod(juce::Time::getMillisecondCounterHiRes() / 700.0, 2.0) < 1.0 || updatePhase != 1;
        if (on) { g.setColour(juce::Colour(0xfff06e6e)); g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre({ (float)updateArea.getX() + 3.5f, (float)updateArea.getCentreY() })); }
        g.setColour(juce::Colour(0xfff06e6e));
        g.drawText(t, updateArea.withTrimmedLeft(14), juce::Justification::centredLeft, false);
    }
    in.removeFromRight(16);
    const juce::String version = "V " MARK_VERSION_STRING + T(" - developed with AI assistance");
    const int vw = juce::GlyphArrangement::getStringWidthInt(uiFont(11.0f), version) + 2;
    g.setColour(p.mu);
    g.drawText(version, in.removeFromLeft(vw), juce::Justification::centredLeft, false);
    in.removeFromLeft(16);
    g.setColour(p.ink);
    g.drawText(flash.isNotEmpty() ? flash : (hint.isNotEmpty() ? hint : T(kDefaultHint)), in, juce::Justification::centredLeft, true);
}

void MainComponent::drawStart(juce::Graphics& g) {
    const auto& p = pal();
    auto body = getLocalBounds().withTrimmedTop(48).withTrimmedBottom(30).reduced(10);
    auto card = startCard(body);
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
    g.drawText(TF("Look: {1} (click the icon)", T(themeMode == ThemeMode::System ? "System" : themeMode == ThemeMode::Dark ? "Dark" : "Light")),
               drop.withY((float)startIconArea.getBottom() + 4.0f).withHeight(14.0f), juce::Justification::centred, false);
    g.setFont(uiFont(17.0f, true)); g.setColour(p.ink);
    g.drawText(T(studio ? "Drop masters or a folder here" : "Drop student files or a folder here"), drop.withY(drop.getY() + 96).withHeight(26), juce::Justification::centred, false);
    g.setFont(uiFont(12.5f)); g.setColour(p.mu);
    g.drawText(T(studio ? "WAV, AIFF, FLAC · stereo or 5.1 (interleaved or split mono) · BWF timecode is used"
                        : "WAV, AIFF, FLAC, MP3, M4A, video (MP4, MOV), Moodle ZIP, grading worksheet and REAPER projects · a folder brings all files in it"),
               drop.withY(drop.getY() + 124).withHeight(20), juce::Justification::centred, true);
    // (only when no row of buttons is under the card: there is no room for both on a small screen)
    if (lib.size() > 0 && !renameBtn.isVisible() && !folioOpenBtn.isVisible()) {
        g.setFont(uiFont(12.0f)); g.setColour(p.mu);
        g.drawText(TF(lib.size() == 1 ? "{1} file in this session · Review shows them" : "{1} files in this session · Review shows them", lib.size()),
                   card.withY(card.getBottom() + 12).withHeight(20), juce::Justification::centred, false);
    }
}

void MainComponent::drawFinish(juce::Graphics& g) {
    const auto& p = pal();
    auto body = getLocalBounds().withTrimmedTop(48).withTrimmedBottom(30).reduced(10).reduced(20, 10);
    if (!studio) {
        // Moodle: the grading worksheet and the feedback ZIP
        auto mc = body.removeFromTop(150);
        drawPanel(g, mc.toFloat(), p.pn);
        auto in = mc.reduced(20, 16);
        g.setFont(uiFont(15.0f, true)); g.setColour(p.ink);
        g.drawText(lib.hasWorksheet() ? "Moodle · "_u + lib.worksheetFile().getFileName() + " · "_u + TF("{1} students", (int)lib.worksheet().rows.size() - 1)   // i18n: no
                                      : juce::String("Moodle"), in.removeFromTop(26), juce::Justification::centredLeft, true);   // i18n: no
        g.setFont(uiFont(12.5f)); g.setColour(p.mu);
        g.drawFittedText(lib.hasWorksheet()
            ? T("Export writes the grading worksheet with grades and comments (upload it in Moodle: Grading action > Upload grading worksheet) and feedback_files.zip (Grading action > Upload multiple feedback files in a zip).")
            : T("Drop Moodle's grading worksheet (CSV) into MARK to send grades and comments back. Without it, Export writes the feedback ZIP and a course overview."),
            in.removeFromTop(48), juce::Justification::topLeft, 2, 1.0f);
        body.removeFromTop(14);
    }
    auto card = body.removeFromTop(150);
    drawPanel(g, card.toFloat(), p.pn);
    auto in = card.reduced(20, 16);
    g.setFont(uiFont(15.0f, true)); g.setColour(p.ink);
    Item* it = cur();
    {
        const int n = (int)selectedItems().size();
        const juce::String title = T(studio ? "QC exports · " : "Markers and reports · ");
        g.drawText(n > 1 ? title + TF("{1} selected files", n)
                         : (it ? title + it->file.getFileName() : title.upToFirstOccurrenceOf(" ·"_u, false, false)), in.removeFromTop(26), juce::Justification::centredLeft, true);
    }
    g.setFont(uiFont(12.5f)); g.setColour(p.mu);
    g.drawFittedText(T("For the files selected in the list below or in Review (click, Cmd or Shift click for several; Select all). Markers: REAPER's CSV (Region/Marker Manager > Import). QC list: every finding with timecode in / out for a spreadsheet. Report: a web page or PDF. All in the file's timecode."),
                     in.removeFromTop(48), juce::Justification::topLeft, 2, 1.0f);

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
            if (lib.at(i).qc() == Verdict::Approved) ++ok; else if (lib.at(i).qc() == Verdict::ApprovedWithNotes) ++notes; else ++fix;
        }
        drawPanelTitle(g, list.removeFromTop(34), T(studio ? "Masters" : "Batch overview"), ready == 0 ? juce::String()
                       : studio ? TF("{1} pass · {2} with notes · {3} fail", ok, notes, fix)
                                : TF("{1} approved · {2} with notes · {3} to correct", ok, notes, fix));
        auto head = list.removeFromTop(26).reduced(12, 0);
        g.setFont(uiFont(11.0f, true)); g.setColour(p.mu);
        const int cw = std::max(200, head.getWidth() - 4 * 110 - 170);
        auto col = [&](juce::Rectangle<int>& r, int w) { return r.removeFromLeft(w); };
        { auto h = head; g.drawText(T("File"), col(h, cw), juce::Justification::centredLeft, false); g.drawText(T("Integrated"), col(h, 110), juce::Justification::centredRight, false);
          g.drawText(T("True peak"), col(h, 110), juce::Justification::centredRight, false); g.drawText(T("Markers"), col(h, 110), juce::Justification::centredRight, false);
          g.drawText(T(studio ? "Start TC" : "Result"), col(h, 110), juce::Justification::centredRight, false);
          g.drawText("QC", h, juce::Justification::centredRight, false); }
        finishRows.clear();
        const auto chosen = work.selectedRows();
        auto isSel = [&](int i) { return chosen.empty() ? i == lib.selected() : std::find(chosen.begin(), chosen.end(), i) != chosen.end(); };
        for (int i = 0; i < lib.size(); ++i) {
            auto row = list.removeFromTop(30);
            if (row.getBottom() > list.getBottom() + 30) break;
            finishRows.push_back(row);
            g.setColour(isSel(i) ? p.sel : (i % 2 ? p.zeb : p.pn)); g.fillRect(row);
            const juce::Colour ink = isSel(i) ? p.selInk : p.ink;
            auto r = row.reduced(12, 0);
            Item& x = lib.at(i);
            g.setFont(uiFont(12.5f)); g.setColour(ink);
            g.drawText(x.moodle.ok ? x.displayName() + "  ·  "_u + x.file.getFileName() : !x.parts.isEmpty() ? x.displayName() : x.file.getFileName(), col(r, cw), juce::Justification::centredLeft, true);
            g.setFont(monoFont(11.5f, false));
            if (x.state == Item::State::Ready) {
                int act = 0; for (auto& m : x.markers) if (!m.ignored) ++act;   // i18n: no
                const Preset& pr = lib.presets()[(size_t)lib.presetIndex()];   // not active: "-"
                g.drawText(x.report.integratedLufs > -900 && !pr.isDisabled("lufs") ? juce::String(x.report.integratedLufs, 1) + " LUFS" : juce::String("-"), col(r, 110), juce::Justification::centredRight, false);   // i18n: no
                g.drawText(x.report.truePeakDbtp > -900 && !pr.isDisabled("tp") ? juce::String(x.report.truePeakDbtp, 1) + " dBTP" : juce::String("-"), col(r, 110), juce::Justification::centredRight, false);   // i18n: no
                g.drawText(juce::String(act), col(r, 110), juce::Justification::centredRight, false);
                if (studio) g.drawText(juce::String(formatTimecode(x.tcStart, fps)), col(r, 110), juce::Justification::centredRight, false);
                else {
                    const auto& gr = lib.presets()[(size_t)lib.presetIndex()].grading;
                    juce::String res = x.qc() == Verdict::NeedsCorrection ? juce::String("-")
                                     : gr.mode == Grading::Mode::Grade ? TF("Grade {1}", x.result.grade) : TF("{1} pts", formatNumber(x.result.exercisePoints));
                    if (!x.reviewed) res = "(" + res + ")";
                    g.drawText(res, col(r, 110), juce::Justification::centredRight, false);
                }
                const juce::String v = verdictLabel(x.qc(), studio);
                const float pw = (float)juce::GlyphArrangement::getStringWidthInt(uiFont(10.5f, true), v) + 22.0f;
                drawChip(g, r.toFloat().removeFromRight(pw).withSizeKeepingCentre(pw, 18.0f), v, verdictColour(x.qc()));
            } else {
                g.setColour(isSel(i) ? p.selInk : p.mu);
                g.drawText(x.state == Item::State::Failed ? T(x.error) : T("Analysing ..."), r, juce::Justification::centredRight, true);
            }
        }
        if (lib.size() == 0) {
            g.setFont(uiFont(12.5f)); g.setColour(p.mu);
            g.drawText(T("No files yet. Start: drop the files of an exercise."), list.removeFromTop(40).reduced(12, 0), juce::Justification::centredLeft, false);
        }
    }
    drawPanelOutline(g, listPanel);
}

} // namespace mark

namespace mark {
// the project panel shows when the selected file has a REAPER project (Review page)
bool MainComponent::showsProject() const {
    const Item* it = const_cast<Library&>(lib).current();
    return page == Page::Review && it && it->rpp != nullptr && !focusBtn.getToggleState();   // focus: hidden
}
} // namespace mark

namespace mark {
// the Start card: the drop zone, then what is evaluated (quick selection or preset)
// the Start page's card: centred together with the mode switch above it and the rows of buttons under it
juce::Rectangle<int> MainComponent::startCard(juce::Rectangle<int> body) const {
    const int h = startCardHeight();
    int below = 0;
    for (auto* b : { &resumeBtn, &folioContinueBtn, &renameBtn, &folioNewBtn, &folioOpenBtn }) if (b->isVisible()) below = 28;
    const int block = 50 + h + (below > 0 ? 20 + below : 0);
    const int top = std::max(body.getY() + 56, body.getCentreY() - block / 2 + 50);
    const int w = std::min(640, body.getWidth() - 40);
    return { body.getCentreX() - w / 2, top, w, h };
}

int MainComponent::startCardHeight() const { return 18 + 222 + 18 + quickSetup.preferredHeight() + 18; }
} // namespace mark
