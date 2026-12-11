#pragma once
// MARK core: does the sound fit what the picture shows? (optional per exercise: Preset::syncByAI)
// The computer's own recognisers (on the Mac: Vision for the picture, SoundAnalysis for the sound) name what they
// see and hear; this part compares both. Where the picture shows something that usually makes a sound (a dog, a
// car, a door, glass, water ...) for a while and no fitting sound is heard there, a hint asks Bernd to look.
// Hints only, never a verdict and never points: a sound may be off screen, or left out on purpose.
// Plain C++17, no dependencies.
#include <string>
#include <vector>

namespace mark {

struct SceneLabel { std::string id; float confidence = 0.0f; };     // a recogniser's name for a thing, 0..1
struct SceneFrame { double time = 0.0; std::vector<SceneLabel> labels; };            // picture: one frame (picture time)
struct SoundWindow { double start = 0.0, end = 0.0; std::vector<SceneLabel> labels; };   // sound: one window (file time)

// the group of things that make the same kind of sound ("dog", "dog_bark" and "bark" share one); "" when the
// word names nothing MARK listens for
std::string soundGroup(const std::string& label);

struct SceneHint {
    double start = 0.0, end = 0.0;   // file seconds: where the picture shows it
    std::string group;               // the thing, e.g. "dog"
    std::string label;               // the picture recogniser's own word for it
};

// pictureAt: where the picture's first frame sits on the file's time line (seconds)
// picture labels count from `minPicture` confidence, sound labels from `minSound`; a thing must be seen for at
// least `minSeconds` before a missing sound is a hint
std::vector<SceneHint> sceneHints(const std::vector<SceneFrame>& picture, const std::vector<SoundWindow>& sound, double pictureAt,
                                  float minPicture = 0.4f, float minSound = 0.3f, double minSeconds = 2.0);

} // namespace mark
