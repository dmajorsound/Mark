#pragma once
// Peak meters left of the viewer: one bar per channel of the selected file at the playhead (sample peak, dBFS),
// with a peak hold line, the highest peak as a number and a red clip light (at -0.1 dBFS and above; click resets).
#include "../core/Analysis.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <memory>

namespace mark {

class Meters : public juce::Component {
public:
    // called by the main timer: the file and where the playhead is (only while playing the bars move)
    void update(const std::shared_ptr<const Audio>& audio, double positionSec, bool playing);
    int preferredWidth() const;
    // (tests) fixed levels and holds, dBFS
    void setForTests(std::vector<float> lv) { channels = (int)lv.size(); level = lv; hold = lv; for (auto& h : hold) h += 2.5f; holdTime.assign(lv.size(), 0.0);
                                              clip.assign(lv.size(), false); maxPeak = *std::max_element(hold.begin(), hold.end()); frozen = true; repaint(); }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override { std::fill(clip.begin(), clip.end(), false); maxPeak = -120.0f; repaint(); }
private:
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
