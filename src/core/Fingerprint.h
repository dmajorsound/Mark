#pragma once
// Duplicate submissions: an audio fingerprint per file and a comparison of two of them.
// Method (after Haitsma & Kalker): a mono mix at about 5.5 kHz, 1024-point frames every 256 samples (~46 ms),
// 17 log-spaced bands from 300 to 2000 Hz; each frame gives 16 bits, the sign of the band-energy difference across
// the bands and across time. Gain changes and lossy coding change few bits; trimming is found by the offset search.
// Quiet frames (below -60 dBFS) are flagged and left out of the comparison, so two quiet files do not look alike.
#include "Analysis.h"
#include <cstdint>
#include <vector>

namespace mark {

constexpr uint32_t kFpQuiet = 0x80000000u;   // flag in a frame word: too quiet to compare
std::vector<uint32_t> audioFingerprint(const Audio& a);
double fingerprintHopSeconds();

struct FpMatch {
    double similarity = 0.0;   // share of equal bits at the best offset (0.5 = unrelated, 1 = identical)
    double offsetSec = 0.0;    // where b begins in a (b cut at the start: positive)
    int frames = 0;            // frames compared there
};
// offsets up to maxOffsetSec are searched; fewer than minFrames compared frames: similarity 0
FpMatch compareFingerprints(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b, double maxOffsetSec = 30.0, int minFrames = 100);
// the threshold MARK reports as "almost the same audio"
constexpr double kDuplicateSimilarity = 0.80;   // unrelated audio: about 0.5; a trimmed copy off the frame grid: about 0.85

} // namespace mark
