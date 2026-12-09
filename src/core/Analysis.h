#pragma once
// MARK core: the machine analysis of one audio file.
// Plain C++17, no JUCE and no operating-system calls, so the same code runs on macOS and (later) Windows.
#include <cstdint>
#include <string>
#include <vector>
#include "Music.h"
#include "SpeechCheck.h"

namespace mark {

// The decoded audio, one vector per channel (order as in the file: L R C LFE Ls Rs for 5.1).

// A decoded Dolby E stream: what was in the carrier and which programme MARK shows
struct DolbyEInfo {
    bool decoded = false;
    std::string config;                     // "5.1+2"
    std::vector<std::string> programmes;    // "5.1", "Stereo" ...
    int programme = 0;                      // the one in Audio::ch
    int pair = 0, bits = 0;                 // the carrier pair (0 = ch 1/2) and word length
    double frameRate = 0.0;                 // the video frame rate the stream was made for
    int frames = 0, badFrames = 0;          // bursts decoded, bursts the decoder rejected
    std::vector<double> badTimes;           // where those bursts start (seconds), grouped
    std::string error;                      // decoding not possible (no decoder in this build ...)
};

struct Audio {
    double sampleRate = 48000.0;
    int bitsPerSample = 0;          // 0 = unknown / not meaningful (MP3, AAC)
    bool lossy = false;             // MP3, AAC: lengths are checked to the frame, not to the sample
    std::vector<std::vector<float>> ch;     // 5.1 always in ITU/SMPTE order here: L R C LFE Ls Rs (see detectSurroundOrder)
    // how the file came in (5.1)
    enum class Layout { Interleaved, SplitMono } layout = Layout::Interleaved;
    int detectedOrder = 0;                  // 5.1 interleaved: 0 unclear, 1 ITU/SMPTE (L R C LFE Ls Rs), 2 film (L C R Ls Rs LFE)
    std::vector<std::string> splitMissing;  // split mono: channels without a file ("Ls")
    bool splitLengthMismatch = false;       // split mono: the files differ in length or sample rate
    int splitFiles = 0;
    double tcStartSec = 0.0;               // BWF time reference (seconds since midnight), 0 if none
    DolbyEInfo dolbyE;                     // set when ch is a programme decoded from a Dolby E carrier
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
    double headSilenceSec = 0.0;    // time before the first sample above -60 dBFS (any channel)
    double tailSilenceSec = 0.0;    // time after the last one

    // stereo
    bool identicalChannels = false; // "mono as stereo": L and R are the same samples
    double correlation = 1.0;       // whole file, L/R
    int silentChannel = -1;         // index of a channel that is digital silence while others are not, else -1

    // 5.1 (6 channels, ITU/SMPTE order)
    Audio::Layout layout = Audio::Layout::Interleaved;
    int detectedOrder = 0, splitFiles = 0;
    double tcStartSec = 0.0;
    std::vector<std::string> splitMissing;
    bool splitLengthMismatch = false;
    double channelPeakDb[8] = { -1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9 };
    double lfeHighRatio = 0.0;              // share of the LFE's energy above ~150 Hz
    double downmixTruePeakDbtp = -1e9, downmixLufs = -1e9, downmixCorrelation = 1.0;   // ITU stereo downmix
    // SMPTE 337 data in a channel pair (Dolby E, AC-3 ...): pair index (0 = ch 1/2), word length, data type (28 = Dolby E)
    int dataPair = -1, dataBits = 0, dataType = -1;
    DolbyEInfo dolbyE;              // the audio is a decoded Dolby E programme
    MeResult me;                    // M&E check: voices found (filled later by the speech search, src/speech)
    MusicResult music;              // music cut: beat jumps and the loop seam (hints only)
    SenseResult sense;              // speech sense and grammar (filled later by the speech search + language model)

    // problems found at a place
    int clippedRuns = 0;
    std::vector<Event> events;      // clipping, silence gaps, out-of-phase (true-peak overs come from the preset)
};

// The full analysis. Lossless, deterministic; about 1-2 s per hour of stereo audio on an M2.
Report analyze(const Audio& a);

// 5.1 interleaved: which channel is the LFE? (the one with almost no energy above ~150 Hz)
// returns 1 for ITU/SMPTE (LFE 4th: L R C LFE Ls Rs), 2 for film / Pro Tools (LFE 6th: L C R Ls Rs LFE), 0 if unclear
int detectSurroundOrder(const Audio& a);
// film order (L C R Ls Rs LFE) -> ITU/SMPTE (L R C LFE Ls Rs), in place
void filmToSmpte(Audio& a);
// the share of a channel's energy above about 150 Hz (0..1; 0 for silence)
double highShare(const std::vector<float>& x, double fs);

// SMPTE 337 burst preambles (Pa/Pb) in a channel pair: Dolby E and other data carried in PCM
struct DataStream { int pair = -1, bits = 0, type = -1; };
DataStream findSmpte337(const Audio& a);
// The bursts of a SMPTE 337 stream in a channel pair: each burst's first sample and its payload (the words after
// Pa Pb Pc Pd up to the next burst, both channels interleaved, big-endian; 16-bit words as 2 bytes, 20/24-bit as 3) -
// what FFmpeg's s337m demuxer hands to the Dolby E decoder.
struct Smpte337Burst { int64_t sample = 0; std::vector<uint8_t> payload; };
std::vector<Smpte337Burst> extractSmpte337(const Audio& a, int pair, int bits);

// True-peak overs above a limit, grouped (gaps under 1 s join): used for the markers of a preset.
std::vector<Event> truePeakOvers(const Report& r, double limitDbtp);

// helpers
double gainToDb(double g);
std::string formatTimecode(double seconds, double fps);       // 00:01:23:12
std::string formatClock(double seconds);                       // 1:23.456  /  1:02:03.456

} // namespace mark
