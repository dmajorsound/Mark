#pragma once
#include "Lang.h"
// MARK's one window: header (logo, views, Start · Review · Finish, help), the page, the footer with hover hints.
#include "Library.h"
#include "Export.h"
#include "Feedback.h"
#include "Settings.h"
#include "GradePanel.h"
#include "Panels.h"
#include "Picture.h"
#include "RenameWindow.h"
#include "Meters.h"
#include "Player.h"
#include "Theme.h"
#include "UpdateCheck.h"
#include "Viewer.h"
#include "ProjectView.h"
#include "QuickSetup.h"
#include "Recorder.h"

namespace mark {

class MainComponent : public juce::Component,
                      public juce::FileDragAndDropTarget,
                      public juce::MenuBarModel,
                      private juce::Timer,
                      private juce::DarkModeSettingListener {
public:
    explicit MainComponent(bool withAudioDevice = true);
    ~MainComponent() override;

    enum class Page { Start, Review, Finish };
    void showPage(Page p);
    void addFiles(const juce::Array<juce::File>& files);   // audio, folders, Moodle ZIP, grading worksheet
    void setThemeMode(ThemeMode m);
    Library& library() { return lib; }
    Viewer& viewer() { return view; }
    void showShortcuts(bool show);
    void seekTo(double t) { seek(t); }
    void setUiScale(float f);   // View > Interface size, Cmd + / Cmd - / Cmd 0 (100 % ... 200 %)

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    void mouseUp(const juce::MouseEvent&) override;

    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int, int) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dropHover = false; repaint(); }

    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex(int, const juce::String&) override;
    void menuItemSelected(int, int) override;

private:
    void timerCallback() override;
    void mouseMove(const juce::MouseEvent&) override;
    void darkModeSettingChanged() override;
    void applyTheme();
    void refreshAll();
    void selectFile(int i);
    void addMarkerAtPlayhead();
    void toggleIgnore();
    void deleteMarker();
    void deleteMarker(int id);
    void jumpFinding(int dir);
    void chooseFiles();
    void exportMarkers() { exportSelection(ExportWhat::Markers); }
    void exportSelection(ExportWhat what);
    std::vector<Item*> selectedItems();
    void fileMenu(int row);
    void stepFile(int dir);
    // L: the problem spots one after the other, 2 s before each marker to 3 s after it (a region: to its end + 1 s);
    // the markers the list shows (its filter), ignored ones left out; L again, Space or Esc: stop
    void startTour();
    void stopTour(bool stopPlayer);
    void tourStep();
    struct TourSpot { double from, to; int markerId; juce::String text; };
    std::vector<TourSpot> tour;
    int tourAt = -1;
    // the microphone: N records a voice note at the selected marker (or a new one at the playhead), D dictates the
    // feedback text (Whisper writes it down); the same key again stops
    void toggleVoiceNote();
    void toggleDictation();
    void playVoiceNote();                     // Shift N: the selected marker's voice note
    std::unique_ptr<juce::AudioDeviceManager> noteDm;
    juce::SoundPlayer notePlayer;
    void finishRecording();
    Recorder rec;
    enum class RecMode { None, Note, Dictate } recMode = RecMode::None;
    int noteMarker = -1;
    juce::File noteItemFile;                  // the file the note belongs to (the selection may change meanwhile)
    bool dictating = false;                   // Whisper is writing the dictation down
    void nextToReview();                      // Shift Down / Return in the points: the next file not reviewed yet
    void commentForAll(const std::string& checkId);   // right-click on a finding
    // A: the submission and the preset's reference mix at the same place, the reference brought to the submission's
    // loudness (integrated); Shift A: choose another reference. Kept per preset in the settings
    void toggleReference();
    void chooseReference();
    void loadReference(const juce::File& f);
    void referenceOff();
    std::shared_ptr<const Audio> refAudio;    // the reference as decoded (unchanged)
    juce::File refFile;
    double refLufs = -1e9;
    bool refLoading = false, abRef = false;   // abRef: the player plays the reference now
    void flashVerdict();                      // the QC choice for a moment in the footer
    // the gaps between the columns are handles: drag them to make the file list or the findings wider
    struct Divider : juce::Component {
        std::function<void(int)> onDrag;   // total x movement since the drag started
        std::function<void()> onEnd;
        bool over = false;
        bool horizontal = false;           // a bar between two areas one above the other (drags up and down)
        explicit Divider(bool h = false) : horizontal(h) { setMouseCursor(h ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::LeftRightResizeCursor); }
        void paint(juce::Graphics& g) override {
            if (!over) return;
            g.setColour(pal().accent);
            const auto b = getLocalBounds().toFloat();
            g.fillRoundedRectangle(horizontal ? b.withSizeKeepingCentre(b.getWidth() - 20.0f, 3.0f) : b.withSizeKeepingCentre(3.0f, b.getHeight() - 20.0f), 1.5f);
        }
        void mouseEnter(const juce::MouseEvent&) override { over = true; repaint(); }
        void mouseExit(const juce::MouseEvent&) override { over = false; repaint(); }
        void mouseDrag(const juce::MouseEvent& e) override { if (onDrag) onDrag(horizontal ? e.getDistanceFromDragStartY() : e.getDistanceFromDragStartX()); }
        void mouseUp(const juce::MouseEvent&) override { if (onEnd) onEnd(); }
    } workDivider, findDivider, markerDivider { true }, projectDivider { true }, meterDivider;
    int metersW = 0;   // the meter column's width (dragged); 0 = as wide as the meters want

    // ---- the panels of the Review page: each can be folded (to a strip) and zoomed (Z: the panel under the mouse
    //      fills the window under the header; Z again brings the layout back) ----
    enum PanelId { pWork, pMeters, pView, pProject, pMarkers, pRight, kPanels };
    bool collapsed[kPanels] {};
    int zoomed = -1;
    juce::Component* panelComponent(int id);
    int panelUnderMouse();
    void toggleCollapsed(int id);
    void toggleZoom(int id);
    // a folded panel: a strip with its name and an arrow (side columns: upright; stacked panels: a title bar)
    struct Strip : juce::Component {
        juce::String title; bool upright = true;
        std::function<void()> onOpen;
        bool over = false;
        void paint(juce::Graphics& g) override;
        void mouseEnter(const juce::MouseEvent&) override { over = true; repaint(); }
        void mouseExit(const juce::MouseEvent&) override { over = false; repaint(); }
        void mouseUp(const juce::MouseEvent& e) override { if (e.mouseWasClicked() && onOpen) onOpen(); }
    } strips[kPanels];
    // the two small buttons in a panel's title bar: fold, zoom
    struct PanelTools : juce::Component {
        std::function<void()> onFold, onZoom;
        bool zoomedState = false, upright = true;
        int over = -1;
        void paint(juce::Graphics& g) override;
        void mouseMove(const juce::MouseEvent& e) override { const int o = e.x < getWidth() / 2 ? 0 : 1; if (o != over) { over = o; repaint(); } }
        void mouseExit(const juce::MouseEvent&) override { over = -1; repaint(); }
        void mouseUp(const juce::MouseEvent& e) override { if (!e.mouseWasClicked()) return; if (e.x < getWidth() / 2) { if (onFold) onFold(); } else if (onZoom) onZoom(); }
    } tools[kPanels];
    int projectH = 170;   // the REAPER project panel's height (dragged)
    int pictureSnap = 1;   // picture window: clip snap 0 off, 1 frames, 2 seconds
    int workW = 236, findW = 318, markersH = 200, dragStartW = 0;
    float uiScale = 1.0f;
    bool realWindow = false;
    void copyFindings();
    void seek(double t);
    Item* cur() { return lib.current(); }
    juce::String hintFor(juce::Component* c) const;
    juce::Rectangle<int> footerArea() const { return getLocalBounds().removeFromBottom(30); }
    void drawFooter(juce::Graphics&);
    void drawStart(juce::Graphics&);
    void drawFinish(juce::Graphics&);
    void loadSettings();
    void saveSettings();

    Library lib;
    Player player;
    Lnf lnf;
    Viewer view;
    QuickSetup quickSetup { lib };   // Start: what is evaluated (quick selection or a preset)
    ProjectView project;   // the student's REAPER project under the player (when the file has one)
    bool showsProject() const;
    int startCardHeight() const;
    juce::Rectangle<int> startCard(juce::Rectangle<int> body) const;
    Meters meters;   // peak meters left of the viewer
    WorkList work { lib };
    Findings findings { lib };
    GradePanel grade { lib };
    // the right column: Findings and Grade as tabs (F / G)
    struct RightColumn : juce::Component {
        juce::TextButton tabF { T("Findings") }, tabG { T("Grade") };
        juce::String note;
        void paint(juce::Graphics& g) override {
            const auto& p = pal();
            drawPanel(g, getLocalBounds().toFloat(), p.pn);
            juce::Graphics::ScopedSaveState st(g);
            juce::Path clip; clip.addRoundedRectangle(getLocalBounds().toFloat(), 10.0f); g.reduceClipRegion(clip);
            drawPanelTitle(g, getLocalBounds().removeFromTop(34), "", "");
            g.setFont(uiFont(11.5f)); g.setColour(p.mu);
            g.drawText(note, getLocalBounds().removeFromTop(34).withTrimmedLeft(tabG.getRight() + 8).withTrimmedRight(10 + kTitleTools), juce::Justification::centredRight, true);
        }
        void paintOverChildren(juce::Graphics& g) override { drawPanelOutline(g, getLocalBounds()); }
        void resized() override {
            tabF.setBounds(8, 4, 86, 26);
            tabG.setBounds(94, 4, 74, 26);
            for (auto* c : getChildren()) if (c != &tabF && c != &tabG) c->setBounds(getLocalBounds().withTrimmedTop(35).reduced(2, 0).withTrimmedBottom(3));
        }
    } right;
    void updateRightNote();
    int sideTab = 0;
    juce::String feedbackLang { "de" };   // follows MARK's language
    int saveCounter = 0;
    // the running session (files, worksheet, selection, order), saved all the time; after a crash: "Resume"
    juce::String lastSessionJson;
    juce::TextButton resumeBtn;
    juce::var lastSession;                 // read at the start
    // ---- the grading folder (Bewertungsmappe): one exercise in a folder of its own ----
    // In it: the list of files (where they are; they are not copied), this exercise's settings and criteria (its own
    // copy: changing a preset later does not change it), every review and voice note. File(): none is open (the
    // reviews are then kept in the data folder, as before).
    juce::File folioDir;
    juce::String folioJsonSaved;
    juce::StringArray folioMissing;        // files of the folder not found when it was opened (kept in its list)           // what was written last (written again only when something changed)
    static juce::File folioFile(const juce::File& dir) { return dir.getChildFile("MARK grading folder.json"); }   // i18n: no
    static bool isFolio(const juce::File& dir) { return folioFile(dir).existsAsFile(); }
    void newFolio();                       // asks for a name and a place; the files in the list come along
    void makeFolio(const juce::File& dir); // the list (and its reviews) into this new folder
    void chooseFolio();                    // "Open a grading folder ..."
    void openFolio(const juce::File& dir);
    void closeFolio();                     // the list emptied: no folder open any more
    void saveFolio(const juce::var& session);
    juce::StringArray recentFolios() const;   // newest first, only those still there
    void rememberFolio(const juce::File& dir);
    void updateFolioButtons();
    juce::TextButton folioContinueBtn, folioMoreBtn, folioNewBtn, folioOpenBtn;
    // points changed after grading: the grading as it was, and when it last changed (the dialog waits until the
    // typing has stopped)
    Grading gradeBase;
    juce::String gradeBaseKey, gradeSeenKey;
    int gradeBasePreset = -1;
    double gradeChangedAt = 0.0;
    bool gradeAsking = false;
    void watchGrading();                   // from the timer
    void askRescale(const Grading& from, const Grading& to);
    void saveSession();
    void resumeSession();
    static juce::File sessionFile();
    juce::String teacher, course;
    bool studio = false;          // Studio QC: masters, flags, timecode, CSV; no grades, Moodle or feedback sheets
public:
    void setStudioMode(bool s);
    void setAppLanguage(Lang l);
private:
    std::unique_ptr<SettingsWindow> settingsWin;
    std::unique_ptr<CriteriaWindow> criteriaWin;   // the Start page: every value of the selection
    SettingsHost settingsHost();                   // what the settings and the criteria window need from the main window
    void openCriteria();
    std::unique_ptr<PictureWindow> pictureWin;
    std::unique_ptr<RenameWindow> renameWin;
    juce::TextButton renameBtn { T("Rename files ...") };
    juce::TextButton selectAllBtn { T("Select all") };   // Finish: every file for the exports
    std::vector<juce::Rectangle<int>> finishRows;    // Finish: where each file's row is (click selects)
    int finishAnchor = -1;
    void updatePicture();
    std::shared_ptr<Reel> shownReel; double shownLen = -1, shownTc = -1, shownFps = -1;
    juce::PopupMenu appleExtras;
public:
    void showPicture(bool show);   // the picture reference window (V)
    void showRename(std::vector<int> items);   // batch renaming (empty: every file of the session)
    void removeFiles(std::vector<int> rows);   // off the list (Delete / Backspace in the file list, or the right-click menu)
    RenameWindow* renameWindowForTests() { return renameWin.get(); }
    Meters& metersForTests() { return meters; }
    PictureWindow* pictureWindowForTests() { return pictureWin.get(); }
    void openSettings(int page = 0);
    void moveDataFolderTo(juce::File to);
    void assignRpp(std::vector<int> rows);
    void resetReviews(std::vector<int> rows);
    void exportSettingsFile();
    void importSettingsFile();
    SettingsWindow* settingsWindowForTests() { return settingsWin.get(); }
    void refreshAllForTests() { refreshAll(); }
    void makeFolioForTests(const juce::File& d) { makeFolio(d); }
    void openFolioForTests(const juce::File& d) { openFolio(d); }
    juce::File folioForTests() const { return folioDir; }
    void askRescaleForTests(const Grading& from, const Grading& to) { askRescale(from, to); }
    CriteriaWindow* criteriaWindowForTests() { openCriteria(); return criteriaWin.get(); }
    void showSideTab(int t);   // 0 Findings, 1 Grade (F / G)
    // after an export: a small window with "Show in Finder" and "Finish the review ..."
    void showExportDone(const juce::String& message, const juce::File& folder);
    // finish: save, empty the list, delete MARK's temporary files (the unpacked ZIPs) and the crash session
    void finishReview();
    void setFocus(bool on);   // Ctrl 0: only the waveform, the markers and the findings / grading
    // the panels (0 files, 1 meters, 2 waveform, 3 REAPER project, 4 markers, 5 findings): fold / zoom, for the tests
    void foldForTests(int id) { toggleCollapsed(id); }
    void trackZoomForTests(int steps) { project.zoomTracks(steps); resized(); }   // REAPER view: vertical zoom
    void zoomForTests(int id) { toggleZoom(id); }
private:
    FeedbackInfo feedbackInfo() const;
    void exportMoodle();
    void exportFeedbackSheets();
    juce::File lastExportFolder;
    static juce::int64 tempFilesSize();
    // a last look for typos before feedback leaves MARK; calls go() when it is fine (or Bernd says export anyway)
    void checkSpellingThen(const std::vector<Item*>& items, std::function<void()> go);
    MarkerList markers { lib };
    juce::TextButton tabStart { T("Start") }, tabReview { T("Review") }, tabFinish { T("Finish") };
    juce::TextButton viewWave { T("Wave") }, viewXray { T("X-ray") }, pictureBtn { T("Picture") }, stereoBtn { T("Stereo") };
    // the listening level (not the files): a slider, Alt+click = 0 dB, and two dims (-10 dB, -20 dB)
    struct MonitorSlider : juce::Slider {
        void mouseDown(const juce::MouseEvent& e) override { if (e.mods.isAltDown()) { setValue(0.0, juce::sendNotificationSync); return; } juce::Slider::mouseDown(e); }
        void mouseDrag(const juce::MouseEvent& e) override { if (!e.mods.isAltDown()) juce::Slider::mouseDrag(e); }
    };
    MonitorSlider monitor;
    juce::TextButton dim1 { "-10" }, dim2 { "-20" };   // i18n: no
    void applyMonitor();
    // focus: only the waveform, the markers and the findings / grading (meters, scopes and the REAPER project hidden)
    juce::TextButton focusBtn { T("Focus") };
    juce::TextButton help { "?" };
    juce::TextButton prevFile, prev { T("Prev") }, playBtn { T("Play") }, next { T("Next") }, nextFile;
    juce::TextButton zoomOut { T("-") }, zoomIn { T("+") }, addMarker { T("Marker") }, ignore { T("Ignore") }, tourBtn { T("Listen to spots") };
    juce::TextButton chooseBtn { T("Choose files ...") }, exportBtn { T("Export REAPER markers ...") }, reportBtn { T("Export report ...") }, copyBtn { T("Copy findings") };
    juce::TextButton moodleBtn { T("Export for Moodle ...") }, sheetsBtn { T("Feedback sheets ...") }, qcListBtn { T("Export QC list ...") };
    juce::TextButton modeTeach { T("Teaching") }, modeStudio { T("Studio QC") };
    juce::ComboBox startPreset;
    struct TimeDisplay : juce::Component {
        std::function<juce::String()> text;
        void paint(juce::Graphics& g) override {
            g.setFont(monoFont(16.0f, true)); g.setColour(pal().ink);
            g.drawText(text ? text() : juce::String(), getLocalBounds(), juce::Justification::centredLeft, true);
        }
    } timeDisplay;
    std::unique_ptr<juce::Drawable> icon;
    juce::Image dmLogo, dmLogoWhite;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ApplicationProperties settings;
    std::unique_ptr<juce::Component> shortcuts;

    Page page = Page::Start;
    ThemeMode themeMode = ThemeMode::System;
    juce::String hint, flash;
    double flashUntil = 0.0;
    bool dropHover = false, wasPlaying = false;
    double fps = 25.0;
    int updatePhase = 0;
    juce::Rectangle<int> iconArea, startIconArea, linkArea, updateArea;
    void cycleTheme();
    std::shared_ptr<const Audio> playerAudio;
    std::unique_ptr<UpdateCheck> updates;
    std::string updTag, updUrl;
    void updateClick();
    void updateMenu();
};

} // namespace mark
