#include "Fingerprint.h"
#include "Music.h"
#include <algorithm>
#include <cmath>

namespace mark {

static constexpr int kN = 1024, kHop = 256, kBands = 17;
static constexpr double kRate = 5512.5;

double fingerprintHopSeconds() { return kHop / kRate; }

std::vector<uint32_t> audioFingerprint(const Audio& a) {
    std::vector<uint32_t> out;
    const int64_t len = a.length();
    if (len <= 0 || a.channels() == 0 || a.sampleRate <= 0) return out;
    // mono at about 5.5 kHz: the mean of blocks (a crude low-pass, enough for bands up to 2 kHz)
    const int dec = std::max(1, (int)std::lround(a.sampleRate / kRate));
    const double fs = a.sampleRate / dec;
    std::vector<float> x;
    x.reserve((size_t)(len / dec + 1));
    for (int64_t i = 0; i + dec <= len; i += dec) {
        double s = 0;
        for (int64_t k = i; k < i + dec; ++k) for (const auto& c : a.ch) s += c[(size_t)k];
        x.push_back((float)(s / (double)(dec * a.channels())));
    }
    if ((int)x.size() < kN) return out;
    // band edges (bins), log-spaced 300..2000 Hz
    int edge[kBands + 1];
    for (int b = 0; b <= kBands; ++b) {
        const double f = 300.0 * std::pow(2000.0 / 300.0, (double)b / kBands);
        edge[b] = std::clamp((int)std::lround(f / fs * kN), 1, kN / 2 - 1);
    }
    std::vector<float> win(kN);
    for (int i = 0; i < kN; ++i) win[(size_t)i] = 0.5f - 0.5f * std::cos(2.0f * 3.14159265f * i / (kN - 1));
    std::vector<float> re(kN), im(kN);
    double prev[kBands] = {};
    bool first = true;
    for (size_t pos = 0; pos + kN <= x.size(); pos += kHop) {
        double rms = 0;
        for (int i = 0; i < kN; ++i) { const float v = x[pos + (size_t)i]; rms += v * v; re[(size_t)i] = v * win[(size_t)i]; im[(size_t)i] = 0.0f; }
        rms = std::sqrt(rms / kN);
        fftRadix2(re, im);
        double e[kBands];
        for (int b = 0; b < kBands; ++b) {
            double s = 1e-12;
            for (int k = edge[b]; k < std::max(edge[b] + 1, edge[b + 1]); ++k) s += (double)re[(size_t)k] * re[(size_t)k] + (double)im[(size_t)k] * im[(size_t)k];
            e[b] = std::log(s);
        }
        uint32_t w = 0;
        if (!first)
            for (int b = 0; b < kBands - 1; ++b)
                if ((e[b] - e[b + 1]) - (prev[b] - prev[b + 1]) > 0) w |= 1u << b;
        if (first || rms < 0.001) w |= kFpQuiet;   // -60 dBFS
        std::copy(e, e + kBands, prev);
        first = false;
        out.push_back(w);
    }
    return out;
}

FpMatch compareFingerprints(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b, double maxOffsetSec, int minFrames) {
    FpMatch best;
    if (a.empty() || b.empty()) return best;
    const int maxOff = (int)std::lround(maxOffsetSec / fingerprintHopSeconds());
    const int na = (int)a.size(), nb = (int)b.size();
    // b[i] lines up with a[i + off]
    for (int off = -std::min(maxOff, nb - 1); off <= std::min(maxOff, na - 1); ++off) {
        int frames = 0, diff = 0;
        const int i0 = std::max(0, -off), i1 = std::min(nb, na - off);
        for (int i = i0; i < i1; ++i) {
            const uint32_t wa = a[(size_t)(i + off)], wb = b[(size_t)i];
            if ((wa | wb) & kFpQuiet) continue;
            ++frames;
            uint32_t d = (wa ^ wb) & 0xFFFFu;
            while (d) { d &= d - 1; ++diff; }
        }
        if (frames < minFrames) continue;
        const double sim = 1.0 - (double)diff / (16.0 * frames);
        if (sim > best.similarity) { best.similarity = sim; best.offsetSec = off * fingerprintHopSeconds(); best.frames = frames; }
    }
    return best;
}

} // namespace mark
