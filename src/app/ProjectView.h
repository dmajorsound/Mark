#pragma once
// The student's REAPER project under the player, drawn as close to REAPER as the project file allows: track headers
// (colour, name, mute, FX, volume / pan envelope buttons), items (colour, name, gain, polarity, take FX, fades and
// crossfades, take envelopes, the waveform when the media files came along), track volume and pan envelopes.
// Same time axis and playhead as the viewer; the items under the playhead lit. Only a picture of the session: the
// sound is always the rendered file's. The project time of the file's first sample: its region (region renders), the
// render range or the project start, corrected by Bernd in frames or seconds.
#include "Library.h"
#include "Theme.h"
#include <functional>
#include <map>
#include <set>

namespace mark {

class ProjectView : public juce::Component, private juce::Timer, private juce::ScrollBar::Listener {
public:
    int toolsInset = 0;   // room at the right of the header for MainComponent's fold / zoom buttons
    ProjectView();
    ~ProjectView() override;
    void setItem(Item* it, double fps);
    // the viewer's view: visible start and length (file seconds), and where its time axis runs (x in this component)
    std::function<double()> getTime;
    std::function<double()> getVisibleStart, getVisibleLength;
    std::function<juce::Range<float>()> getTimeAxis;
    std::function<void(double)> onSeek;     // file seconds
    std::function<void()> onChanged;        // the offset or its start changed: save the review
    std::function<void()> onClose;          // Bernd took the project off this file

    double offsetSeconds() const;           // project time = file time + this
    bool keyPressed(const juce::KeyPress&) override;   // V / P: the selected track's volume / pan envelope
    bool handleKey(const juce::KeyPress&);  // from the main window (V and P while a track is selected)
    bool hasSelectedTrack() const { return selTrack >= 0; }
    void zoomTracks(int steps);              // vertical zoom: + taller, - flatter

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;   // Alt: track height
    void mouseDoubleClick(const juce::MouseEvent&) override;   // on a track header: that track tall / back

private:
    void timerCallback() override;
    void nudge(int frames);
    void startMenu();
    void toggleAll(bool pan);
    juce::Rectangle<int> lanesArea() const;
    int heightOf(int track) const;           // a track's height: REAPER's, zoomed (tall when double-clicked; 0 when hidden)
    int contentHeight() const;               // all tracks
    void scrollBarMoved(juce::ScrollBar*, double) override;
    void updateScrollBar();
    int trackAt(int y) const;                // the track at a height in the view, -1 if none
    juce::Rectangle<int> laneRect(int track) const;   // -1 if the track is scrolled away
    juce::Rectangle<int> headerRect(int track) const;
    juce::Rectangle<int> envButton(int track, bool pan) const;
    float xOfFile(double fileSec) const;
    double fileOfX(float x) const;
    juce::String tc(double sec, bool sign = false) const;
    void loadPeaks();                       // the media files next to the project: their waveforms, in the background
    struct FilePeaks {                      // a media file's waveform: max |x| per 1/100 s
        std::vector<std::vector<float>> ch; // per channel
        std::vector<float> mix;             // of the mono downmix
    };
    const FilePeaks* peaksFor(const std::string& source) const;
    static std::vector<const std::vector<float>*> itemChannels(const FilePeaks&, int chanMode);
    static juce::String channelText(const FilePeaks*, int chanMode);
    void drawItem(juce::Graphics&, const RppTrack&, const RppItem&, juce::Rectangle<float> r, double off, double proj, juce::Range<float> ax) const;
    void drawEnvelope(juce::Graphics&, const RppEnvelope&, bool pan, double base, juce::Rectangle<float> r, double off, juce::Range<float> ax, juce::Colour) const;
    juce::String itemHint(const RppTrack&, const RppItem&) const;
    juce::String trackHint(const RppTrack&) const;

    Item* item = nullptr;
    double fps = 25.0, lastTime = -1.0, lastV0 = -1.0, lastLen = -1.0;
    int scrollY = 0;                        // the vertical scroll of the tracks (px)
    juce::ScrollBar vbar { true };          // shown when the tracks are taller than the view
    int selTrack = -1;                      // the track clicked on (V / P act on it)
    std::set<int> showVol, showPan;         // tracks whose envelopes are shown
    double trackScale = 1.0;                // vertical zoom: 1 = the heights in REAPER
    std::set<int> tall;                     // tracks shown three times as high (double-click on the header)
    juce::TextButton flatterBtn, tallerBtn, mediaBtn;   // vertical zoom; "Find media ..." when files are missing
    juce::File mediaDir;                    // a folder the user pointed to for the media
    int mediaWanted = 0, mediaFound = 0;
    juce::TextButton minusFr, plusFr, minusS, plusS, autoBtn, startBtn, volAll, panAll, closeBtn;
    // waveforms: source file name (lower case) -> peaks per channel
    struct Peaks;
    std::shared_ptr<Peaks> peaks;
    juce::File peaksFor_;                   // the project the peaks belong to
    juce::ThreadPool loader { 1 };
};

} // namespace mark
