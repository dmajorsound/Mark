#pragma once
// MARK core: timeline markers (automatic from the analysis, or set by hand) and the REAPER marker CSV.
#include "Analysis.h"
#include "Preset.h"
#include <string>
#include <vector>

namespace mark {

struct Marker {
    int id = 0;
    double time = 0.0;          // seconds from the file start
    double end = 0.0;           // > time: a region (e.g. a silence gap); else a point
    std::string text;           // shown in the timeline and the feedback sheet
    Status status = Status::Warn;
    bool automatic = false;     // made by the analysis
    bool ignored = false;       // "I": kept in the list, left out of the export and the feedback
    bool edited = false;        // an automatic marker whose text was changed by hand (kept as it is, in any language)
    double value = 0.0;         // the measured value (dBTP, correlation, seconds of a dropout, clipped runs)
    std::string check;          // the check it belongs to ("tp", "clip", "gaps", "phase"; empty = set by hand)
    std::string voiceNote;      // a voice note recorded at this marker (N): the WAV file's full path, empty = none
};

// automatic markers of a report under a preset (clipping, true-peak overs, dropouts, out-of-phase passages)
std::vector<Marker> autoMarkers(const Report& r, const Preset& p, int& nextId);

// REAPER Region/Marker Manager CSV (Import...): "#,Name,Start,End,Length"; ignored markers are left out.
// offsetSec shifts every time (the project's start), e.g. a REAPER project that starts at 1:00:00:00.
std::string reaperCsv(const std::vector<Marker>& markers, double offsetSec = 0.0);

// text safe for one CSV cell (no commas, quotes or line breaks)
std::string csvSafe(const std::string& s);

} // namespace mark
