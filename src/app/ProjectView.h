#pragma once
// The student's REAPER project under the player: its tracks and items on the same time axis as the viewer, one
// playhead, the items under the playhead lit. Only a picture of the session: the sound is always the rendered file's.
// The project time of the file's first sample is the render range's start, corrected by Bernd in frames or seconds.
#include "Library.h"
#include "Theme.h"
#include <functional>

namespace mark {

class ProjectView : public juce::Component, private juce::Timer {
public:
    ProjectView();
    void setItem(Item* it, double fps);
    // the viewer's view: visible start and length (file seconds), and where its time axis runs (x in this component)
    std::function<double()> getTime;
    std::function<double()> getVisibleStart, getVisibleLength;
    std::function<juce::Range<float>()> getTimeAxis;
    std::function<void(double)> onSeek;     // file seconds
    std::function<void()> onChanged;        // the offset changed: save the review
    std::function<void()> onClose;          // Bernd took the project off this file

    double offsetSeconds() const;           // project time = file time + this
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void timerCallback() override;
    void nudge(int frames);
    juce::Rectangle<int> lanesArea() const;
    int laneH() const;
    float xOfFile(double fileSec) const;
    double fileOfX(float x) const;
    juce::String tc(double sec, bool sign = false) const;

    Item* item = nullptr;
    double fps = 25.0, lastTime = -1.0, lastV0 = -1.0, lastLen = -1.0;
    int scrollTracks = 0;   // the first track shown (many tracks: the wheel scrolls)
    juce::TextButton minusFr { "-1 Fr" }, plusFr { "+1 Fr" }, minusS { "-1 s" }, plusS { "+1 s" }, autoBtn, closeBtn;   // i18n: no (units)
};

} // namespace mark
