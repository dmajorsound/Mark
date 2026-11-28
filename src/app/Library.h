#pragma once
// The files of a review session: decoded and analysed in the background (batch is the standard: every dropped file
// is analysed at once, two at a time). Only the selected file keeps its audio in memory; the others keep their
// report, overview peaks and spectrogram.
#include "../core/Analysis.h"
#include "../core/Markers.h"
#include "../core/Preset.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <memory>

namespace mark {

// min/max overview, 256 samples per bucket, per channel
struct Peaks {
    int bucket = 256;
    std::vector<std::vector<float>> mn, mx;
};

// spectrogram magnitudes: cols x rows (log frequency 30 Hz .. 20 kHz, row 0 = lowest), 0..255 = -120..0 dB.
// Column c is centred at startSec + (c + 0.5) * secondsPerCol.
struct Spectro {
    int cols = 0, rows = 0;
    double startSec = 0.0, secondsPerCol = 0.0;
    std::vector<uint8_t> v;
};

// Two FFT sizes like a multi-resolution analyser: 8192 points below ~500 Hz (fine frequency steps for the bass),
// 2048 above (sharp in time), blended between 350 and 700 Hz. Rows between two FFT bins are interpolated, so the
// low end has no steps. s0..s1: the sample range, cols: the time columns. cancel: stops early (returns nullptr).
std::shared_ptr<Spectro> computeSpectro(const Audio& a, int64_t s0, int64_t s1, int cols, int rows,
                                        const std::atomic<int>* generation = nullptr, int myGeneration = 0);

struct Item {
    juce::File file;
    enum class State { Queued, Analysing, Ready, Failed } state = State::Queued;
    juce::String error, format;           // format, e.g. WAV, PCM 48 kHz 24 bit
    std::shared_ptr<const Audio> audio;   // only for the selected item
    Report report;
    std::vector<Check> checks;
    Verdict verdict = Verdict::Approved;
    std::vector<Marker> markers;
    int nextMarkerId = 1;
    std::shared_ptr<const Peaks> peaks;
    std::shared_ptr<const Spectro> spectro;
};

class Library : private juce::AsyncUpdater {
public:
    Library();
    ~Library() override;

    static bool canOpen(const juce::File& f);
    static bool canOpenOrFolder(const juce::File& f);   // a folder: every audio file in it (and its sub-folders)
    static juce::String wildcard();

    void add(const juce::Array<juce::File>& files);   // already listed files are not added twice
    int size() const { return (int)items.size(); }
    Item& at(int i) { return *items[(size_t)i]; }
    int selected() const { return sel; }
    void select(int i);                               // loads the audio of that file (for the player)
    Item* current() { return sel >= 0 && sel < size() ? items[(size_t)sel].get() : nullptr; }

    const std::vector<Preset>& presets() const { return presetList; }
    int presetIndex() const { return preset; }
    void setPreset(int i);                            // checks and automatic markers again, hand markers stay

    std::function<void()> onChange;                   // message thread: something was analysed / loaded
    void waitForAll(int timeoutMs);                   // (tests)

private:
    struct Job;
    void handleAsyncUpdate() override;
    void apply(Item& it);
    static bool decode(const juce::File& f, Audio& out, juce::String& format, juce::String& error);
    std::vector<std::unique_ptr<Item>> items;
    std::vector<Preset> presetList;
    int preset = 0, sel = -1;
    juce::ThreadPool pool { 2 };
    std::shared_ptr<std::atomic<bool>> alive;
    friend struct Job;
};

} // namespace mark
