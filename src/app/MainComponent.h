#pragma once
// MARK's one window: header (logo, views, Start · Review · Finish, help), the page, the footer with hover hints.
#include "Library.h"
#include "Export.h"
#include "Panels.h"
#include "Player.h"
#include "Theme.h"
#include "UpdateCheck.h"
#include "Viewer.h"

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
    void addFiles(const juce::Array<juce::File>& files) { lib.add(files); }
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
    void jumpFinding(int dir);
    void chooseFiles();
    void exportMarkers() { exportSelection(ExportWhat::Markers); }
    void exportSelection(ExportWhat what);
    std::vector<Item*> selectedItems();
    void fileMenu(int row);
    void stepFile(int dir);
    // the gaps between the columns are handles: drag them to make the file list or the findings wider
    struct Divider : juce::Component {
        std::function<void(int)> onDrag;   // total x movement since the drag started
        std::function<void()> onEnd;
        bool over = false;
        Divider() { setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); }
        void paint(juce::Graphics& g) override {
            if (!over) return;
            g.setColour(pal().accent);
            g.fillRoundedRectangle(getLocalBounds().toFloat().withSizeKeepingCentre(3.0f, (float)getHeight() - 20.0f), 1.5f);
        }
        void mouseEnter(const juce::MouseEvent&) override { over = true; repaint(); }
        void mouseExit(const juce::MouseEvent&) override { over = false; repaint(); }
        void mouseDrag(const juce::MouseEvent& e) override { if (onDrag) onDrag(e.getDistanceFromDragStartX()); }
        void mouseUp(const juce::MouseEvent&) override { if (onEnd) onEnd(); }
    } workDivider, findDivider;
    int workW = 236, findW = 318, dragStartW = 0;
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
    WorkList work { lib };
    Findings findings { lib };
    MarkerList markers { lib };
    juce::TextButton tabStart { "Start" }, tabReview { "Review" }, tabFinish { "Finish" };
    juce::TextButton viewWave { "Wave" }, viewXray { "X-ray" };
    juce::TextButton help { "?" };
    juce::TextButton prevFile, prev { "Prev" }, playBtn { "Play" }, next { "Next" }, nextFile;
    juce::TextButton zoomOut { "-" }, zoomIn { "+" }, addMarker { "Marker" }, ignore { "Ignore" };
    juce::TextButton chooseBtn { "Choose files ..." }, exportBtn { "Export REAPER markers ..." }, reportBtn { "Export report ..." }, copyBtn { "Copy findings" };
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
