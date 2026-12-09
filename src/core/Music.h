#pragma once
// MARK core: the music cut analysis. Hints only (Info markers, never points off):
//   - where the beat of a rhythmic passage jumps (a cut off the beat grid)
//   - whether the file loops cleanly: the beat runs on over the seam, no click, no level jump
// Method: onset strength from the spectral flux of a mono mix (about 11 kHz, 512-point FFT, 11.6 ms hop),
// tempo from its autocorrelation, beats by dynamic programming (Ellis 2007), then the places where the
// beat grid breaks inside steady passages. Plain C++17, no dependencies.
#include <cstdint>
#include <string>
#include <vector>

namespace mark {

struct Audio;

struct MusicHit {
    enum class Kind { BeatJump, LoopBeat, LoopClick, LoopLevel };
    Kind kind = Kind::BeatJump;
    double time = 0.0;        // seconds (the loop hints sit at the end of the file)
    double value = 0.0;       // BeatJump / LoopBeat: the shift in ms; LoopClick: the step in dB over the signal; LoopLevel: dB
};

struct MusicResult {
    bool done = false;
    bool rhythmic = false;           // a steady beat was found (else no beat hints)
    double bpm = 0.0;
    double confidence = 0.0;         // 0..1: how clearly the onset pattern repeats at that tempo
    int beats = 0;                   // beats over the whole file (at the tempo found)
    std::vector<double> beatTimes;   // the beat grid (seconds), for the tests and a later view
    std::vector<MusicHit> hits;
    // the loop seam (end -> start): measured always, judged in the hints
    double loopShiftMs = 0.0;        // how far the beat after the end misses the first beat (+ late, - early)
    double seamStepDb = -120.0;      // the sample step at the seam over the typical step near it (dB; > ~12 = click)
    double seamLevelDb = 0.0;        // level of the last 250 ms minus the first 250 ms
};

MusicResult analyzeMusic(const Audio& a);

// in-place radix-2 FFT (n a power of two), used by the onset analysis
void fftRadix2(std::vector<float>& re, std::vector<float>& im);

} // namespace mark
