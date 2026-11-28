#pragma once
// MARK core: the machine analysis of one audio file.
// Plain C++17, no JUCE and no operating-system calls, so the same code runs on macOS and (later) Windows.
#include <cstdint>
#include <string>
#include <vector>

namespace mark {

// The decoded audio, one vector per channel (order as in the file: L R C LFE Ls Rs for 5.1).
struct Audio {
    double sampleRate = 48000.0;
    int bitsPerSample = 0;          // 0 = unknown / not meaningful (MP3, AAC)
    bool lossy = false;             // MP3, AAC: lengths are checked to the frame, not to the sample
    std::vector<std::vector<float>> ch;
    int64_t length() const { return ch.empty() ? 0 : (int64_t)ch[0].size(); }
    int channels() const { return (int)ch.size(); }
};

// An event the analysis found at a place in the file (becomes an automatic marker).
struct Event {
    enum class Kind { Clipping, TruePeakOver, SilenceGap, OutOfPhase };
    Kind kind;
    double start = 0.0, end = 0.0;  // seconds
    double value = 0.0;             // e.g. highest true peak in dBTP, lowest correlation
    int count = 0;                  // e.g. clipped sample runs inside
};

struct Report {
    // file
    double sampleRate = 0.0;
    int channels = 0, bitsPerSample = 0;
    bool lossy = false;
    int64_t lengthSamples = 0;
    double durationSec = 0.0;

    // loudness (EBU R128 / ITU-R BS.1770-4)
    double integratedLufs = -1e9;   // -1e9 = silent / not measurable
    double loudnessRangeLu = 0.0;
    double maxShortTermLufs = -1e9, maxMomentaryLufs = -1e9;
    double truePeakDbtp = -1e9, samplePeakDbfs = -1e9;
    std::vector<float> shortTerm;   // LUFS every 100 ms (3 s window), for the loudness curve
    std::vector<float> truePeak10ms;// dBTP of each 10 ms frame (all channels), for the over markers

    // stereo
    bool identicalChannels = false; // "mono as stereo": L and R are the same samples
    double correlation = 1.0;       // whole file, L/R
    int silentChannel = -1;         // index of a channel that is digital silence while others are not, else -1

    // problems found at a place
    int clippedRuns = 0;
    std::vector<Event> events;      // clipping, silence gaps, out-of-phase (true-peak overs come from the preset)
};

// The full analysis. Lossless, deterministic; about 1-2 s per hour of stereo audio on an M2.
Report analyze(const Audio& a);

// True-peak overs above a limit, grouped (gaps under 1 s join): used for the markers of a preset.
std::vector<Event> truePeakOvers(const Report& r, double limitDbtp);

// helpers
double gainToDb(double g);
std::string formatTimecode(double seconds, double fps);       // 00:01:23:12
std::string formatClock(double seconds);                       // 1:23.456  /  1:02:03.456

} // namespace mark
