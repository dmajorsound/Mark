#pragma once
// MARK's voice search for the M&E check. Three open models, all MIT licensed, all offline:
//   1. Silero VAD (via whisper.cpp)   - where could there be a voice? (whole file, fast)
//   2. Demucs htdemucs_ft vocals      - separate the voice from music and effects in those stretches
//                                       (internal only: nobody listens to the separated voice)
//   3. Whisper small (whisper.cpp)    - are there understandable words in the separated voice?
// Without the libraries in the build, speechAvailable() is false and runMeCheck() reports why.
#include "../core/Analysis.h"
#include <atomic>
#include <functional>
#include <string>

namespace mark {

bool speechAvailable();

// the three model files (see speechModels() for names and download addresses)
struct SpeechModelPaths {
    std::string vad, demucs, whisper;
};

struct SpeechModelInfo {
    const char* key;        // "vad", "demucs", "whisper"
    const char* file;       // file name in <data folder>/Models
    const char* url;        // download address
    double megabytes;       // download size (for the progress and the question)
    const char* label;      // shown to Bernd
};
const std::vector<SpeechModelInfo>& speechModels();

// progress 0..1 and what is happening ("Listening for voices", "Separating 3 of 12" ...)
using SpeechProgress = std::function<void(double, const std::string&)>;

// Searches the whole file. Fills MeResult::hits with Words / Walla / Singing stretches (file seconds).
MeResult runMeCheck(const Audio& a, const SpeechModelPaths& models, const SpeechProgress& progress = {},
                    const std::atomic<bool>* cancel = nullptr);

// band-limited resampling (windowed sinc), used for the 16 kHz (VAD, Whisper) and 44.1 kHz (Demucs) copies
std::vector<float> resample(const float* x, size_t n, double fsIn, double fsOut);

} // namespace mark
