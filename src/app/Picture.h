#pragma once
#include "Lang.h"
// The picture reference: one video, or several clips on a reel (placed by their source timecode or by hand,
// gaps black), shown in its own window in sync with the playhead.
#include <juce_gui_extra/juce_gui_extra.h>
#include "Media.h"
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
    juce::String error;
};

struct Reel {
    std::vector<ReelClip> clips;   // later clips cover earlier ones where they overlap
    int offsetFrames = 0;          // sync offset of the whole reel (+ = picture later)
    double end() const { double e = 0; for (auto& c : clips) e = std::max(e, c.at + c.info.duration); return e; }
    // the clip shown at time t (the last one covering it), -1 for black
    int clipAt(double t) const {
        for (int i = (int)clips.size() - 1; i >= 0; --i)
            if (clips[(size_t)i].error.isEmpty() && t >= clips[(size_t)i].at && t < clips[(size_t)i].at + clips[(size_t)i].info.duration) return i;
        return -1;
    }
    juce::var toVar() const;
    static std::shared_ptr<Reel> fromVar(const juce::var& v);
};

// Opens a clip and places it: by its timecode (relative to the file's start timecode) when it has one that falls near
// the file, else after the last clip.
void addClip(Reel& reel, const juce::File& f, double fileTcStart, double fileLength);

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
    void addFiles(const juce::StringArray& paths);
    void chooseFiles();
    // for the snapshot test: render the frame at t now (blocking)
    void renderNowForTests(double t);

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray& files, int, int) override { addFiles(files); }
private:
    void timerCallback() override;
    juce::Rectangle<int> pictureArea() const;
    juce::Rectangle<int> stripArea() const;
    double xToTime(int x) const;
    int timeToX(double t) const;
    int clipUnder(juce::Point<int>) const;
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
    juce::Image frame; juce::String frameClip; double frameTime = -1.0;
    int dragClip = -1; double dragFrom = 0.0, dragAt0 = 0.0; bool scrubbing = false;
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
