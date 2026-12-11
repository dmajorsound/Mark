#pragma once
// The Start page's choice of what is evaluated: a quick selection (tiles for the checks, channels, loudness
// standard, points) or a saved exercise preset. The quick selection is the standard; nothing is loaded behind
// Bernd's back. "Save as preset ..." keeps a quick selection as a named exercise preset.
#include "Library.h"
#include <functional>

namespace mark {

class QuickSetup : public juce::Component {
public:
    explicit QuickSetup(Library& l);
    void refresh();                          // after a preset change elsewhere (settings, import)
    void setStudio(bool s) { studio = s; refresh(); }   // studio QC: no points
    int preferredHeight() const;
    std::function<void()> onChanged;         // presets or the choice changed: save the settings
    std::function<void()> onCriteria;        // "Assessment criteria ...": the window with every value of the selection
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Tile { const char* name; const char* hint; std::vector<std::string> checks; };
    static const std::vector<Tile>& tiles();
    bool quickMode() const;
    Preset& quick();
    void apply(std::function<void(Preset&)> change);   // change the quick selection and use it
    void saveAsPreset();

    Library& lib;
    void chooseVideo();
    juce::TextButton quickBtn, presetBtn, saveBtn, criteriaBtn, videoBtn;
    juce::TextButton syncBy[5];              // what the sync is judged by: reference / guide, 2-pop, transients, movement, AI picture
    juce::Label syncByLabel;
    bool syncRow() const;                    // the row of the sync methods is shown (the sync tile is on)
    juce::ComboBox material;
    juce::TextEditor truePeak, copies, syncTol;
    juce::Label matLabel, tpLabel, tpUnit, cpLabel, cpUnit, syLabel, syUnit;
    std::shared_ptr<juce::FileChooser> chooser;
    juce::OwnedArray<juce::TextButton> tileBtns;
    juce::ComboBox presetBox, channels, rate, loudness;
    juce::TextEditor maxPoints, passPoints;
    juce::Label chLabel, rtLabel, ldLabel, ptLabel, passLabel;
    bool updating = false, studio = false;
};

} // namespace mark
