#pragma once
// Dolby E: what MARK needs to know about a stream without decoding it (the frame header), and how a decoded
// stream becomes a programme. The decoding itself is in src/media (FFmpeg).
#include "Analysis.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mark {

struct DolbyEHeader {
    bool ok = false;
    int wordBits = 0;        // 16, 20 or 24
    int progConf = -1;       // 0..23
    int channels = 0;        // 4, 6 or 8
    double frameRate = 0.0;  // 23.976 ... 30
    int sampleRate = 0;      // the decoder's output rate: 1792 samples per video frame
};

// the header of one burst payload (as extractSmpte337 returns it)
DolbyEHeader parseDolbyEHeader(const uint8_t* data, size_t size);

// the programme configuration: "5.1+2", and the channel count of each programme in output order
std::string dolbyEConfigName(int progConf);
std::vector<int> dolbyEProgrammeSizes(int progConf);
// "5.1", "Stereo", "Mono", "4.0", "7.1"
std::string dolbyEProgrammeName(int channels);

// All decoded channels of a Dolby E stream (Dolby E channel numbering: a 5.1 programme is L R C LFE Ls Rs,
// the same as MARK's internal 5.1 order), at the carrier's sample rate and aligned to it.
struct DolbyEStream {
    Audio all;                       // every channel of every programme
    DolbyEInfo info;                 // config, programmes, frames, bad frames
    std::vector<int> firstChannel;   // per programme: its first channel in `all`
    std::vector<int> size;           // per programme: its channel count
};

// one programme as MARK's audio (the carrier's timecode and bit depth kept)
Audio dolbyEProgramme(const DolbyEStream& s, int programme);
// the same, taking the programme's channels out of `s` (no copy: a long 5.1 master is gigabytes); s.info stays
Audio takeDolbyEProgramme(DolbyEStream& s, int programme);

} // namespace mark
