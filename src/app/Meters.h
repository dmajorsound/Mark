#pragma once
// Peak meters left of the viewer: one bar per channel of the selected file at the playhead (sample peak, dBFS),
// with a peak hold line, the highest peak as a number and a red clip light (at -0.1 dBFS and above; click resets).
// Under the bars a scope: stereo a goniometer (Lissajous, M up, S across) with the correlation; 5.1 a surround
// analyzer (the channel levels as a polygon over the ITU speaker positions, phantom sources between coherent
// neighbours, the LFE as a bar). A click on the scope hides it (and shows it again).
#include "../core/Analysis.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <functional>
#include <memory>

namespace mark {

class Meters : public juce::Component {
public:
    // called by the main timer: the file and where the playhead is (only while playing the bars move)
    void update(const std::shared_ptr<const Audio>& audio, double positionSec, bool playing);
    int preferredWidth(int forHeight = -1) const;   // forHeight: the height it will get (the scope needs room)
    // (tests) fixed levels and holds, dBFS
    void setForTests(std::vector<float> lv) { channels = (int)lv.size(); level = lv; hold = lv; for (auto& h : hold) h += 2.5f; holdTime.assign(lv.size(), 0.0);
                                              clip.assign(lv.size(), false); maxPeak = *std::max_element(hold.begin(), hold.end()); frozen = true;
                                              scopeForTests(); repaint(); }
    void scopeForTests();   // (tests) a wide stereo cloud / a front-heavy 5.1 picture
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    bool scopeShown() const { return showScope; }
    void setScopeShown(bool s) { showScope = s; if (auto* p = getParentComponent()) p->resized(); repaint(); }
    std::function<void(bool)> onScopeToggled;
private:
    juce::Rectangle<float> scopeArea() const;
    void paintGonio(juce::Graphics&, juce::Rectangle<float>);
    void paintSurround(juce::Graphics&, juce::Rectangle<float>);
    bool showScope = true;
    std::vector<juce::Point<float>> gonio;   // M/S points of the last ~40 ms
    float correlation = 0.0f;
    std::vector<float> rms;                  // dBFS per channel (smoothed), for the surround analyzer
    std::vector<float> pairCorr;             // L-C, C-R, R-Rs, Rs-Ls, Ls-L
    std::vector<float> level, hold;      // dBFS
    std::vector<double> holdTime;
    std::vector<bool> clip;
    float maxPeak = -120.0f;
    double lastPos = -1.0;
    uint32_t lastMs = 0;
    int channels = 2;
    bool frozen = false;   // (tests)
};

} // namespace mark
