#pragma once
// MARK core: reads a REAPER project (.rpp) far enough to draw its arrangement next to the render as close to REAPER
// as a project file allows: tracks (name, colour, mute, volume, FX), items (position, length, name, colour, gain,
// polarity, fades / crossfades, take FX, take envelopes, source file), track volume and pan envelopes, markers and
// regions, and where the render starts in project time.
// MARK plays nothing from the project: the sound always comes from the rendered file.
#include <cstdint>
#include <string>
#include <vector>

namespace mark {

struct RppEnvPoint { double time = 0.0, value = 0.0; int shape = 0; };   // shape: 0 linear, 1 square, 2-5 curves
struct RppEnvelope {
    std::vector<RppEnvPoint> points;   // track envelopes: project seconds; take envelopes: seconds from the item start
    bool active = false, visible = false;
    bool empty() const { return points.empty(); }
};

struct RppFade { double length = 0.0; int shape = 0; double curve = 0.0; };

struct RppItem {
    double position = 0.0, length = 0.0;   // project seconds
    std::string name;                      // the active take's name (else its source file name)
    std::string sourceFile;                // the active take's source, as written in the project (student's path)
    double sourceOffset = 0.0, playRate = 1.0;
    double gain = 1.0;                     // item volume x take volume (linear); < 0: polarity inverted
    // the active take's channel mode (CHANMODE): 0 as the file is, 1 stereo reversed, 2 mono downmix,
    // 3 mono left, 4 mono right, 5.. mono of channel (mode - 2); higher modes (stereo pairs) are shown as the file is
    int chanMode = 0;
    bool muted = false;
    uint32_t colour = 0;                   // 0xRRGGBB + 0x1000000 when set
    RppFade fadeIn, fadeOut;
    std::vector<std::string> takeFx;       // names of the active take's FX
    RppEnvelope volEnv, panEnv;            // the active take's envelopes
};

struct RppTrack {
    std::string name;
    int depth = 0;                         // folder depth (0 = top level)
    int height = 0;                        // the height in REAPER's arrange view (TRACKHEIGHT, px; 0: REAPER's default)
    bool folder = false, folderCollapsed = false;   // a folder; its children hidden in the arrange view (BUSCOMP x 2)
    bool hidden = false;                   // not shown in REAPER's arrange view (hidden there, or in a collapsed folder)
    bool muted = false, soloed = false;
    double volume = 1.0, pan = 0.0;        // fader (linear), pan -1 (L) .. +1 (R)
    uint32_t colour = 0;                   // 0xRRGGBB + 0x1000000 when set
    std::vector<std::string> fx;           // FX names in the chain ("ReaEQ (Cockos)")
    std::vector<bool> fxBypassed;
    RppEnvelope volEnv, panEnv;            // VOLENV2 / PANENV2 (after the FX, as REAPER shows them)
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
    bool rendersRegions = false;           // one file per region
    // the region a rendered file belongs to (its name in the file name, as REAPER's $region does), -1: none
    int regionForFile(const std::string& fileName) const;
    double end() const;                    // the last item's end
    int itemCount() const;
};

// The project against its render: what in the project is not in the rendered file. renderStart / renderLength in
// project seconds (the file's first sample and its length).
//   "after"  items that start after the end of the file      "before" items that end before the file starts
//   "muted"  items on muted tracks, and muted items           "solo"   tracks soloed: only they were rendered
// one note per item (solo: per soloed track), in project order
struct RppRenderNote {
    std::string kind, track, item;
    double position = 0.0;                 // project seconds (solo: 0)
};
std::vector<RppRenderNote> rppRenderNotes(const RppProject& p, double renderStart, double renderLength);

// false: not a REAPER project (error says why)
bool parseRpp(const std::string& text, RppProject& out, std::string& error);

// REAPER's colours in a project file: the OS colour with 0x1000000 set; returns 0xRRGGBB, or -1 for "no colour"
int64_t rppColourToRgb(uint32_t c);
// the fade's gain at x (0..1 along the fade, rising), close to REAPER's shapes
double rppFadeGain(const RppFade& f, double x);

} // namespace mark
