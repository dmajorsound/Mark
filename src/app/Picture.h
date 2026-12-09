#pragma once
#include "Lang.h"
// The picture reference: one video, or several clips on a reel (placed by their source timecode or by hand,
// gaps black), on one or more video tracks, shown in its own window in sync with the playhead.
// The top track wins: where it has a clip, that clip is seen; where it has a gap, the track below shows through.
#include <juce_gui_extra/juce_gui_extra.h>
#include "Media.h"
#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace mark {

struct ReelClip {
    juce::File file;
    VideoInfo info;
    double at = 0.0;          // where the clip starts on the file's time line (seconds from the first sample)
    bool byTimecode = false;  // placed by its source timecode (else by hand / one after the other)
    bool locked = false;      // cannot be dragged (right-click: Lock / Unlock)
    int track = 0;            // video track: 0 = V1 (bottom); a higher track covers the lower ones
    juce::String error;
};

// the clip seen at time t: the one on the highest track covering it (on one track the later clip wins), -1 for black
int topClipAt(const std::vector<ReelClip>& clips, double t);

struct Reel {
    std::vector<ReelClip> clips;   // higher tracks cover lower ones; on one track later clips cover earlier ones
    int offsetFrames = 0;          // sync offset of the whole reel (+ = picture later)
    double end() const { double e = 0; for (auto& c : clips) e = std::max(e, c.at + c.info.duration); return e; }
    int clipAt(double t) const { return topClipAt(clips, t); }
    int tracks() const { int n = 1; for (auto& c : clips) n = std::max(n, c.track + 1); return n; }
    void compactTracks();   // no empty tracks in between: the used tracks renumbered from V1 up
    juce::var toVar() const;
    static std::shared_ptr<Reel> fromVar(const juce::var& v);
};

// Opens a clip and places it on the given track: by its timecode (relative to the file's start timecode) when it has
// one that falls near the file, else after the last clip of that track.
void addClip(Reel& reel, const juce::File& f, double fileTcStart, double fileLength, int track = 0);

class PictureView : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer {
public:
    PictureView();
    ~PictureView() override;
    // the reel of the selected file (nullptr: none selected)
    void setReel(std::shared_ptr<Reel> reel, double fileLength, double tcStart, double fps);
    std::function<double()> getTime;            // the playhead (file seconds)
    std::function<void(double)> onSeek;
    std::function<void()> onReelChanged;        // clips added, moved or removed: save the review
    std::function<void(bool)> onShareChanged;   // "Same picture for all files" switched
    void setShared(bool on) { shareBtn.setToggleState(on, juce::dontSendNotification); }
    void addFiles(const juce::StringArray& paths, int track = 0);
    // clip snap: 0 off, 1 frames, 2 seconds (an app setting: kept by the main window)
    void setSnap(int mode);
    std::function<void(int)> onSnapChanged;
    // the picture off for this file (audio-only submissions): nothing plays along; the clips stay for later
    void setPictureOff(bool off);
    std::function<void(bool)> onPictureOffChanged;
    void setViewForTests(double start, double span) { viewStart = start; viewSpan = span; clampView(); repaint(); }
    void chooseFiles();
    // for the snapshot test: render the frame at t now (blocking)
    void renderNowForTests(double t);

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify(const juce::MouseEvent&, float scale) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray& files, int x, int y) override;
private:
    void timerCallback() override;
    // the window from the bottom up: button row, then the timeline (snap and zoom row, ruler, the tracks), the picture
    int laneH() const;
    int timelineH() const;
    juce::Rectangle<int> pictureArea() const;
    juce::Rectangle<int> timelineArea() const;   // ruler + tracks, with the track names on the left
    juce::Rectangle<int> rulerArea() const;      // timecode ruler: click or drag = playhead
    juce::Rectangle<int> stripArea() const;      // ruler + tracks without the names column: the time axis
    juce::Rectangle<int> laneRect(int track) const;   // track == tracks(): the empty lane on top for a new track
    int trackAtY(int y) const;                   // -1: not on a track
    double fullSpan() const;
    double span() const { return viewSpan > 0.0 ? viewSpan : fullSpan(); }
    void clampView();
    void zoomAround(double factor, double t);
    double xToTime(int x) const;                 // within the file (for the playhead)
    double xToTimeFree(int x) const;             // unclamped (for moving clips)
    int timeToX(double t) const;
    int clipUnder(juce::Point<int>) const;
    double snapClip(int clip, double at, double& guide) const;   // grid, then clip edges and the playhead
    void changed();
    void request(double t);
    void askTimecode(int clip);   // "Start at timecode ..."
    void showOffset();            // the reel's offset into the field (as -hh:mm:ss:ff)
    void takeOffset();            // the typed offset onto the reel

    struct Server;
    std::unique_ptr<Server> server;
    std::shared_ptr<Reel> reel;
    double length = 0.0, tc0 = 0.0, fps = 25.0;
    juce::TextButton addBtn { T("Add clips ...") }, minus { T("-1 fr") }, plus { T("+1 fr") }, minusSec { T("-1 s") }, plusSec { T("+1 s") }, shareBtn { T("Same picture for all files") };
    juce::Label offsetLabel { {}, T("TC offset") };
    juce::TextEditor offsetField;   // the picture's offset against the audio, typed as timecode
    juce::Label snapLabel { {}, T("Snap") };
    juce::ComboBox snapBox;
    juce::TextButton offBtn { T("Picture off") }, clearBtn { T("Remove all") };
    bool off = false;
    juce::TextButton zoomOut { juce::String::fromUTF8("\xe2\x88\x92") }, zoomIn { "+" }, zoomFit { T("Fit") };   // i18n: no (the minus sign)
    juce::Image frame; juce::String frameClip; double frameTime = -1.0;
    int snap = 1;
    double viewStart = 0.0, viewSpan = 0.0;   // the visible part of the timeline (span 0: all of it)
    int dragClip = -1, dragTrack = -1, hoverClip = -1; double dragFrom = 0.0, dragAt0 = 0.0, guideAt = -1.0; bool scrubbing = false, dragging = false;
    double lastShown = -1.0;
};

class PictureWindow : public juce::DocumentWindow {
public:
    PictureWindow();
    void closeButtonPressed() override { setVisible(false); }
    PictureView& view() { return *pv; }
private:
    PictureView* pv;
};

} // namespace mark
