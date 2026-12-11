#pragma once
// What the picture shows and what the sound is, named by the computer's own recognisers (macOS: Vision for the
// picture, SoundAnalysis for the sound, both on this computer: nothing leaves it). MARK compares both in the core
// (Scene.h) and sets hints only. Other systems: not available yet.
#include "Scene.h"
#include "Analysis.h"
#include <atomic>
#include <string>
#include <vector>

namespace mark::sceneai {

bool available();
// the picture of a video, one frame every `everySec` seconds (picture time); false and `error` when it cannot be read
bool pictureLabels(const std::string& videoPath, std::vector<SceneFrame>& out, std::string& error, const std::atomic<bool>* cancel, double everySec = 1.0);
// the sound, in windows of about one second (file time)
bool soundLabels(const Audio& audio, std::vector<SoundWindow>& out, std::string& error, const std::atomic<bool>* cancel);

} // namespace mark::sceneai
