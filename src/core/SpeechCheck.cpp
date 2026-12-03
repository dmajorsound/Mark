#include "SpeechCheck.h"
#include "Preset.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace mark {

Status meStatus(const SpeechHit& h, int sensitivity) {
    if (h.kind == SpeechHit::Kind::Singing) return Status::Pass;   // songs stay in an M&E
    const bool words = h.kind == SpeechHit::Kind::Words;
    switch (sensitivity) {
        case 0:   // lenient: a clear sentence fails, a few unsure words are a note, walla is ignored
            if (words) return h.words >= 4 && h.confidence >= 0.75 ? Status::Fail : Status::Info;
            return Status::Pass;
        case 2:   // strict: any voice
            return Status::Fail;
        default:  // normal
            return words ? Status::Fail : Status::Info;
    }
}

// ---- singing or speaking ----
// YIN pitch (de Cheveigné & Kawahara 2002) every 10 ms, then the share of voiced frames that sit in held notes.
double sustainedPitchShare(const float* x, size_t n, double fs) {
    const int win = (int)std::lround(fs * 0.040), hop = (int)std::lround(fs * 0.010);
    const int minLag = (int)(fs / 1000.0), maxLag = (int)(fs / 70.0);
    if (n < (size_t)(win + maxLag) || hop <= 0) return 0.0;
    // loudness gate: frames more than 40 dB under the loudest frame are not counted
    std::vector<double> rms;
    for (size_t s = 0; s + (size_t)(win + maxLag) <= n; s += (size_t)hop) {
        double e = 0; for (int i = 0; i < win; ++i) e += (double)x[s + (size_t)i] * x[s + (size_t)i];
        rms.push_back(std::sqrt(e / win));
    }
    const double peak = rms.empty() ? 0.0 : *std::max_element(rms.begin(), rms.end());
    if (peak < 1e-5) return 0.0;
    std::vector<double> cents(rms.size(), 0.0);   // 0 = unvoiced
    std::vector<double> d((size_t)maxLag + 1);
    for (size_t f = 0; f < rms.size(); ++f) {
        if (rms[f] < peak * 0.01) continue;
        const float* fr = x + f * (size_t)hop;
        // difference function and its cumulative mean normalised form
        d[0] = 1.0;
        double run = 0;
        for (int tau = 1; tau <= maxLag; ++tau) {
            double s = 0;
            for (int i = 0; i < win; ++i) { const double v = (double)fr[i] - fr[i + tau]; s += v * v; }
            run += s;
            d[(size_t)tau] = run > 0 ? s * tau / run : 1.0;
        }
        int best = -1;
        for (int tau = minLag; tau <= maxLag; ++tau)
            if (d[(size_t)tau] < 0.15) { while (tau + 1 <= maxLag && d[(size_t)tau + 1] < d[(size_t)tau]) ++tau; best = tau; break; }
        if (best < 0) continue;   // aperiodic: unvoiced
        // parabolic refinement of the lag
        double lag = best;
        if (best > minLag && best < maxLag) {
            const double a = d[(size_t)best - 1], b = d[(size_t)best], c = d[(size_t)best + 1];
            const double den = a - 2 * b + c;
            if (std::abs(den) > 1e-12) lag += 0.5 * (a - c) / den;
        }
        cents[f] = 1200.0 * std::log2(fs / lag / 55.0) + 1.0;   // +1 so that 0 stays "unvoiced"
    }
    // held notes: runs of voiced frames within +-50 cents of the run's mean, at least 150 ms long
    int voiced = 0, held = 0;
    size_t f = 0;
    while (f < cents.size()) {
        if (cents[f] == 0.0) { ++f; continue; }
        size_t g = f; double sum = 0; int cnt = 0;
        while (g < cents.size() && cents[g] != 0.0 && (cnt == 0 || std::abs(cents[g] - sum / cnt) < 50.0)) { sum += cents[g]; ++cnt; ++g; }
        voiced += cnt;
        if (cnt >= 15) held += cnt;
        f = g;
    }
    return voiced > 0 ? (double)held / voiced : 0.0;
}

bool isWhisperFiller(const std::string& text) {
    std::string t;
    for (char c : text) if (std::isalnum((unsigned char)c) || c == ' ') t += (char)std::tolower((unsigned char)c);
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    while (!t.empty() && t.back() == ' ') t.pop_back();
    static const char* fillers[] = { "thank you", "thanks for watching", "thank you for watching", "you", "bye", "okay",
                                     "vielen dank", "danke", "untertitel", "amaraorg", "untertitelung", "copyright", "subtitles",
                                     "music", "musik", "applause", "laughter", "silence" };
    if (t.empty()) return true;
    for (auto* f : fillers) if (t == f || t.rfind(std::string(f) + " ", 0) == 0 && t.size() < std::string(f).size() + 12) return true;
    return t.find("untertitel") != std::string::npos || t.find("amara") != std::string::npos || t.find("subtitles by") != std::string::npos;
}

} // namespace mark
