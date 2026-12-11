#pragma once
// The Settings window (Cmd ,): General, Audio, Grade scale, Presets, Sheets. Everything is saved at once.
#include "Library.h"
#include "SheetLayout.h"
#include "Theme.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace mark {

// what the settings change in the app (MainComponent fills these in)
struct SettingsHost {
    std::function<int()> getLanguage;              std::function<void(int)> setLanguage;     // 0 Deutsch, 1 English
    std::function<juce::String()> getTeacher;      std::function<void(const juce::String&)> setTeacher;
    std::function<juce::String()> getCourse;       std::function<void(const juce::String&)> setCourse;
    std::function<double()> getFps;                std::function<void(double)> setFps;
    std::function<int()> getTheme;                 std::function<void(int)> setTheme;        // 0 System, 1 Dark, 2 Light
    std::function<float()> getUiScale;             std::function<void(float)> setUiScale;
    std::function<bool()> getStudio;               std::function<void(bool)> setStudio;
    std::function<double()> getDefaultTc;          std::function<void(double)> setDefaultTc;   // seconds
    std::function<void()> presetsChanged;          // saved to disk, the app updates
    std::function<void()> scaleChanged;
    std::function<void(juce::File)> moveDataFolder;   // {} = back to the standard place
    std::function<void()> exportSettings, importSettings;
    std::function<juce::String(const SheetLayout&)> sheetHtml;   // the preview: the current file (or an example) in a layout
    juce::AudioDeviceManager* devices = nullptr;
    Library* lib = nullptr;
};

// presets and the grade scale as files / JSON (Presets: <data folder>/presets.json)
juce::var presetToVar(const Preset& p);
Preset presetFromVar(const juce::var& v);
juce::var scaleToVar(const GradeScale& s);
GradeScale scaleFromVar(const juce::var& v);
bool loadPresets(std::vector<Preset>& out);
void savePresets(const std::vector<Preset>& p);
void fillPresetCombo(juce::ComboBox& c, const std::vector<Preset>& ps, bool withQuick);   // grouped by folder

// the sample rates a preset can ask for (the Start page and the criteria window use the same list):
// index 0 = any, then 44.1, 48, 88.2, 96, 176.4, 192 kHz; a submission passes only at exactly this rate
juce::StringArray sampleRateNames();
double sampleRateAt(int index);          // 0 = any
int sampleRateIndex(double rate);        // the nearest entry of the list

class SettingsWindow : public juce::DocumentWindow {
public:
    SettingsWindow(SettingsHost host, int page = 0);
    void closeButtonPressed() override { setVisible(false); }
    void showPage(int page);
    void rebuild();   // after a change of language: the page again, the tabs and the title
};

// The assessment criteria of one preset before the files come in: the assignment text, the delivery rules, the limits
// of the checks, the points criteria and the deductions (the same form as Settings > Presets, for one preset).
class CriteriaWindow : public juce::DocumentWindow {
public:
    CriteriaWindow(SettingsHost host, int presetIndex);
    void closeButtonPressed() override { setVisible(false); }
    void reload();   // the preset changed on the Start page
};

} // namespace mark
