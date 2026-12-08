#pragma once
// MARK core: reads a REAPER project (.rpp) far enough to show its arrangement next to the render: tracks, items
// (position, length, name, muted), markers and regions, and where the render starts in project time.
// MARK plays nothing from the project: the sound always comes from the rendered file.
#include <string>
#include <vector>

namespace mark {

struct RppItem {
    double position = 0.0, length = 0.0;   // project seconds
    std::string name;                      // the active take's name (else its source file name)
    bool muted = false;
};

struct RppTrack {
    std::string name;
    int depth = 0;                         // folder depth (0 = top level)
    std::vector<RppItem> items;
};

struct RppMarker {
    double position = 0.0, end = -1.0;     // end >= 0: a region
    std::string name;
};

struct RppProject {
    std::vector<RppTrack> tracks;
    std::vector<RppMarker> markers;
    double projectTcOffset = 0.0;          // PROJOFFS: the project timecode at project time 0 (seconds)
    double renderStart = 0.0;              // where the render begins in project time (see renderSource)
    std::string renderSource;              // "entire project", "custom range", "time selection", "regions"
    double end() const;                    // the last item's end
    int itemCount() const;
};

// false: not a REAPER project (error says why)
bool parseRpp(const std::string& text, RppProject& out, std::string& error);

} // namespace mark
