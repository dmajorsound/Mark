#pragma once
// MARK core: is the sound in sync with the picture? Three measurements, from sure to hint:
//   1. the offset of a submission against a reference (the guide track of the exercise video, or a reference mix):
//      cross-correlation of the onset envelopes, good to a few milliseconds when both share material (dialogue, guide)
//   2. the sync mark: the 2-pop (a 1 kHz burst, one frame long) against the flash frame of the picture
//   3. hints: picture events (hard cuts, sudden changes) against the transients of the sound; where a transient
//      misses a picture event by a few frames, a marker asks Bernd to look. Never a verdict.
//   4. hints from the picture's content: movement that stops at once inside a shot (a hit, a step, a door
//      falling shut) against the transients of the sound. Also never a verdict.
// Bernd chooses per exercise which of them count (Preset::syncBy...).
// The picture comes in as one small brightness value and one change value per frame (made by the media layer).
// Plain C++17, no dependencies.
#include "Scene.h"
#include <string>
#include <vector>

namespace mark {

struct Audio;

// the picture as the sync check needs it: per frame the mean brightness (0-255), the mean change to the frame before,
// and the movement: the largest mean change in one of 4 x 3 parts of the frame (a small object moving shows there)
struct PictureTrack {
    double fps = 25.0;
    std::vector<float> luma, diff, motion;
    bool empty() const { return luma.empty(); }
};

// onset strength of a mono mix: the rise of the level in dB per 2 ms step (0 where the level falls)
constexpr double kSyncHopSec = 0.002;
std::vector<float> onsetEnvelope(const Audio& a);

struct SyncOffset {
    bool found = false;       // a clear peak: both share enough material
    double seconds = 0.0;     // + = the submission is later than the reference
    double confidence = 0.0;  // the correlation at the peak (0..1)
};
// searches offsets up to maxSec in both directions
SyncOffset audioOffset(const Audio& reference, const Audio& submission, double maxSec = 2.0);

// the start of a 2-pop in the first `withinSec` seconds: a 1 kHz burst of 15-100 ms with quiet before and after; -1 if none
double findPop(const Audio& a, double withinSec = 30.0);
// the flash frame in the first `withinSec` seconds: one or two bright frames between dark ones; its start time, -1 if none
double findFlash(const PictureTrack& p, double withinSec = 30.0);

// picture events: hard cuts and sudden changes (frame start times, seconds)
std::vector<double> pictureEvents(const PictureTrack& p);
// movement events inside a shot: movement that stops at once, as in a hit (the last moving frame's start, seconds);
// cuts are left out (they are picture events)
std::vector<double> motionEvents(const PictureTrack& p);
// the strong transients of the sound (seconds)
std::vector<double> audioTransients(const Audio& a);

struct SyncHint { double time = 0.0; double frames = 0.0; };   // picture event (file time); + = the sound comes later

// picture events paired with the nearest transient
struct SyncPairs {
    int pairs = 0;                 // picture events with a transient near them
    int inSync = 0;                // of those: within one frame
    double commonFrames = 0.0;     // the offset most pairs share (0 = in sync or nothing clear)
    std::vector<SyncHint> hints;   // single places to look at
};

struct SyncResult {
    bool done = false;
    bool hasPicture = false;
    double fps = 25.0;
    // 1. reference
    bool hasReference = false;
    SyncOffset offset;
    // 2. sync mark
    double popTime = -1.0, flashTime = -1.0;   // file seconds; -1 = not found
    // 3. hints: cuts against transients
    int pairs = 0;                 // picture events with a transient near them
    int inSync = 0;                // of those: within one frame
    double commonFrames = 0.0;     // the offset most pairs share (0 = in sync or nothing clear)
    std::vector<SyncHint> hints;   // single places to look at
    // 4. hints: movement in the picture against transients (empty when the picture has no movement values)
    SyncPairs content;
    // 5. hints from the recognisers (Preset::syncByAI): the picture shows something that makes a sound, none is heard
    bool sceneDone = false;
    std::vector<SceneHint> scene;
    std::string sceneNote;         // why it could not run (English, translated where shown)
};

// pictureAt: where the picture's first frame sits on the file's time line (seconds; clip start plus the reel's offset)
SyncResult analyzeSync(const Audio& submission, const PictureTrack* picture, double pictureAt, const Audio* reference);

} // namespace mark
