#pragma once
// MARK's media layer (FFmpeg, LGPL): Dolby E decoding and the picture reference.
// Without FFmpeg in the build every function reports that it is not available.
#include "../core/DolbyE.h"
#include "../core/Sync.h"
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mark {

bool mediaAvailable();
std::string mediaVersion();   // "FFmpeg 7.1" or ""

// Decodes the Dolby E stream in channel pair `pair` (word length `bits`, from findSmpte337) to all of its channels,
// resampled to the carrier's rate and placed at the carrier's samples (frame k starts at burst k). Missing or
// damaged frames stay silent and are counted (info.badFrames, info.badTimes).
bool decodeDolbyE(const Audio& carrier, int pair, int bits, DolbyEStream& out, std::string& error,
                  const std::atomic<bool>* cancel = nullptr);

// ---- picture reference ----
struct VideoInfo {
    double duration = 0.0;      // seconds
    double frameRate = 0.0;     // nominal fps
    int width = 0, height = 0;
    double tcStart = -1.0;      // the clip's source timecode in seconds (from the container), -1 if none
    std::string codec, tcString;
};

// One frame, 8-bit BGRA (width * height * 4 bytes, top row first: the byte order of a JUCE ARGB image)
struct VideoFrame {
    int width = 0, height = 0;
    double time = -1.0;         // the frame's start in clip time (seconds)
    std::vector<uint8_t> bgra;
};

// Reads one clip; frames come scaled to fit maxW x maxH (aspect kept). Not thread-safe: one reader per thread.
class VideoReader {
public:
    VideoReader();
    ~VideoReader();
    bool open(const std::string& path, std::string& error);
    const VideoInfo& info() const;
    // the frame shown at clip time t (seconds); sequential calls (playback) decode forward without seeking
    bool frameAt(double t, int maxW, int maxH, VideoFrame& out);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// ---- video files as submissions, and the sync check ----
// The first audio track of a video (or any other media file FFmpeg reads) at its own sample rate.
bool decodeAudioTrack(const std::string& path, Audio& out, std::string& error, const std::atomic<bool>* cancel = nullptr);
// The picture for the sync check: brightness and change per frame (small frames, up to maxSeconds of the clip).
bool readPictureTrack(const std::string& path, PictureTrack& out, std::string& error, const std::atomic<bool>* cancel = nullptr, double maxSeconds = 900.0);

} // namespace mark
