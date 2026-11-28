#pragma once
// MARK core: an exercise preset (the delivery rules) and the traffic-light check of a report against it.
#include "Analysis.h"
#include <string>
#include <vector>

namespace mark {

enum class Status { Pass, Warn, Fail, Info };

struct Preset {
    std::string name;
    // file
    double sampleRate = 48000.0;      // 0 = any
    int minBits = 24;                 // 0 = any (not checked for MP3/AAC)
    int channels = 2;                 // 0 = any
    double expectedLengthSec = 0.0;   // 0 = not checked
    double lengthToleranceSec = 0.0;  // 0 = sample-exact for WAV (MP3/AAC: one frame)
    // loudness
    double targetLufs = -23.0;
    double passTolLu = 1.0, warnTolLu = 2.0;
    double truePeakMax = -1.0;        // PASS at or below
    double truePeakWarn = 0.0;        // WARN up to here, FAIL above
    // stereo and errors
    bool realStereo = true;           // mono-as-stereo is flagged (WARN)
    bool checkSilenceGaps = true;     // digital silence inside the programme (WARN)

    static std::vector<Preset> builtIn();
};

struct Check {
    std::string id, label, value, hint;
    Status status = Status::Info;
};

std::vector<Check> evaluate(const Report& r, const Preset& p);

// QC verdict of all checks: no WARN/FAIL -> Approved, WARN only -> Approved with notes, any FAIL -> Needs correction
enum class Verdict { Approved, ApprovedWithNotes, NeedsCorrection };
Verdict verdictOf(const std::vector<Check>& checks);
const char* verdictText(Verdict v);

} // namespace mark
