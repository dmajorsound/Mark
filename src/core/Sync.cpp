#include "Sync.h"
#include "Analysis.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace mark {

static const double kPi = 3.14159265358979323846;

// mono mix (without the LFE of a 5.1)
static std::vector<float> monoMix(const Audio& a) {
    std::vector<int> use;
    for (int c = 0; c < a.channels(); ++c) if (!(a.channels() >= 6 && c == 3)) use.push_back(c);
    std::vector<float> m((size_t)a.length(), 0.0f);
    if (use.empty()) return m;
    const float g = 1.0f / (float)use.size();
    for (int c : use) { const auto& x = a.ch[(size_t)c]; for (size_t i = 0; i < m.size(); ++i) m[i] += x[i] * g; }
    return m;
}

std::vector<float> onsetEnvelope(const Audio& a) {
    const std::vector<float> m = monoMix(a);
    const double hop = a.sampleRate * kSyncHopSec;
    const size_t n = hop > 0 ? (size_t)((double)m.size() / hop) : 0;
    std::vector<float> db(n), o(n, 0.0f);
    for (size_t i = 0; i < n; ++i) {
        const size_t from = (size_t)((double)i * hop), to = std::min(m.size(), (size_t)((double)(i + 1) * hop));
        double e = 0; for (size_t k = from; k < to; ++k) e += (double)m[k] * m[k];
        db[i] = (float)(10.0 * std::log10(e / (double)std::max<size_t>(1, to - from) + 1e-9));   // floor: -90 dB
    }
    // the rise over the level of the 10 ms before (a slow average), nothing where it falls
    double slow = n ? db[0] : 0.0;
    for (size_t i = 0; i < n; ++i) {
        o[i] = (float)std::max(0.0, (double)db[i] - slow);
        slow += (db[i] - slow) * 0.2;
    }
    return o;
}

SyncOffset audioOffset(const Audio& reference, const Audio& submission, double maxSec) {
    SyncOffset r;
    std::vector<float> a = onsetEnvelope(reference), b = onsetEnvelope(submission);
    const size_t n = std::min(a.size(), b.size());
    if (n < (size_t)(2.0 / kSyncHopSec)) return r;   // under 2 s in common: nothing to say
    auto unit = [](std::vector<float>& v) {
        double mean = 0; for (float x : v) mean += x; mean /= (double)std::max<size_t>(1, v.size());
        double sd = 0; for (float& x : v) { x -= (float)mean; sd += (double)x * x; }
        sd = std::sqrt(sd / (double)std::max<size_t>(1, v.size()));
        if (sd > 1e-9) for (float& x : v) x = (float)(x / sd);
        return sd;
    };
    if (unit(a) < 1e-6 || unit(b) < 1e-6) return r;   // silence
    const int L = (int)std::lround(maxSec / kSyncHopSec);
    std::vector<double> c((size_t)(2 * L + 1), 0.0);
    for (int lag = -L; lag <= L; ++lag) {   // b delayed by lag against a: a[i] ~ b[i + lag]
        const int64_t from = std::max<int64_t>(0, -lag), to = std::min<int64_t>((int64_t)a.size(), (int64_t)b.size() - lag);
        if (to - from < (int64_t)(1.0 / kSyncHopSec)) continue;
        double s = 0;
        for (int64_t i = from; i < to; ++i) s += (double)a[(size_t)i] * b[(size_t)(i + lag)];
        c[(size_t)(lag + L)] = s / (double)(to - from);
    }
    int best = 0; for (int i = 1; i < (int)c.size(); ++i) if (c[(size_t)i] > c[(size_t)best]) best = i;
    // the next best peak outside 30 ms around it: a clear winner?
    double second = 0;
    const int guard = (int)std::lround(0.030 / kSyncHopSec);
    for (int i = 0; i < (int)c.size(); ++i) if (std::abs(i - best) > guard) second = std::max(second, c[(size_t)i]);
    double frac = 0;
    if (best > 0 && best + 1 < (int)c.size()) {
        const double y0 = c[(size_t)best - 1], y1 = c[(size_t)best], y2 = c[(size_t)best + 1], den = y0 - 2 * y1 + y2;
        if (std::abs(den) > 1e-12) frac = 0.5 * (y0 - y2) / den;
    }
    r.confidence = std::max(0.0, std::min(1.0, c[(size_t)best]));
    r.seconds = ((double)(best - L) + frac) * kSyncHopSec;
    r.found = r.confidence >= 0.15 && c[(size_t)best] >= 1.5 * second && best > 0 && best + 1 < (int)c.size();
    return r;
}

double findPop(const Audio& a, double withinSec) {
    const std::vector<float> m = monoMix(a);
    const double fs = a.sampleRate;
    const size_t win = (size_t)(fs * 0.010), hop = (size_t)(fs * 0.005);
    if (win < 16 || m.size() < win) return -1.0;
    const size_t frames = std::min((m.size() - win) / hop + 1, (size_t)(withinSec / 0.005));
    std::vector<float> level(frames), tone(frames);
    const double w = 2.0 * kPi * 1000.0 / fs, coeff = 2.0 * std::cos(w);
    for (size_t f = 0; f < frames; ++f) {
        double s1 = 0, s2 = 0, e = 0;
        for (size_t i = 0; i < win; ++i) { const double x = m[f * hop + i]; const double s0 = x + coeff * s1 - s2; s2 = s1; s1 = s0; e += x * x; }
        const double p = (s1 * s1 + s2 * s2 - coeff * s1 * s2) * 2.0 / (double)win;   // energy of the 1 kHz part
        level[f] = (float)(10.0 * std::log10(e / (double)win + 1e-12));
        tone[f] = e > 1e-12 ? (float)std::min(1.0, p / e) : 0.0f;
    }
    for (size_t f = 0; f < frames; ++f) {
        if (!(tone[f] > 0.8f && level[f] > -50.0f)) continue;
        size_t g = f; while (g < frames && tone[g] > 0.8f && level[g] > -50.0f) ++g;
        const double len = (double)(g - f) * 0.005 + 0.005;
        float peak = -200.0f; for (size_t k = f; k < g; ++k) peak = std::max(peak, level[k]);
        // quiet (20 dB down) for 150 ms before and after
        bool quiet = true;
        const size_t q = 30;
        for (size_t k = (f > q + 2 ? f - q - 2 : 0); k + 2 < f && quiet; ++k) quiet = level[k] < peak - 20.0f;
        for (size_t k = g + 2; k < std::min(frames, g + 2 + q) && quiet; ++k) quiet = level[k] < peak - 20.0f;
        if (len >= 0.015 && len <= 0.100 && quiet) {
            // the first sample of the burst: where the signal first passes a quarter of its peak
            const size_t from = f > 2 ? (f - 2) * hop : 0, to = std::min(m.size(), g * hop + win);
            float pk = 0; for (size_t i = from; i < to; ++i) pk = std::max(pk, std::fabs(m[i]));
            for (size_t i = from; i < to; ++i) if (std::fabs(m[i]) >= 0.25f * pk) return (double)i / fs;
        }
        f = g;
    }
    return -1.0;
}

double findFlash(const PictureTrack& p, double withinSec) {
    const size_t n = std::min(p.luma.size(), (size_t)(withinSec * p.fps));
    for (size_t i = 1; i + 1 < n; ++i) {
        if (p.luma[i] < 150.0f) continue;
        size_t j = i; while (j + 1 < n && p.luma[j + 1] >= p.luma[i] - 30.0f) ++j;   // one or two bright frames
        if (j - i <= 1 && j + 1 < n && p.luma[i - 1] <= p.luma[i] - 80.0f && p.luma[j + 1] <= p.luma[i] - 80.0f) return (double)i / p.fps;
        i = j;
    }
    return -1.0;
}

std::vector<double> pictureEvents(const PictureTrack& p) {
    std::vector<double> out;
    const int n = (int)p.diff.size();
    for (int i = 1; i < n; ++i) {
        // far over what the frames around it change (the median of the 12 frames on each side), and clearly visible
        std::vector<float> near;
        for (int k = std::max(1, i - 12); k <= std::min(n - 1, i + 12); ++k) if (k != i) near.push_back(p.diff[(size_t)k]);
        if (near.empty()) continue;
        std::nth_element(near.begin(), near.begin() + (long)near.size() / 2, near.end());
        const float med = near[near.size() / 2];
        if (p.diff[(size_t)i] >= 12.0f && p.diff[(size_t)i] >= 6.0f * med + 6.0f) {
            if (!out.empty() && (double)i / p.fps - out.back() < 0.2) continue;   // one event, not a burst of them
            out.push_back((double)i / p.fps);
        }
    }
    return out;
}

std::vector<double> motionEvents(const PictureTrack& p) {
    std::vector<double> out;
    const int n = (int)p.motion.size();
    if (n < 5) return out;
    // the cuts: no movement event in the frame of a cut or right next to it
    std::vector<bool> cut((size_t)n, false);
    for (double e : pictureEvents(p)) {
        const int f = (int)std::lround(e * p.fps);
        for (int k = f - 1; k <= f + 1; ++k) if (k >= 0 && k < n) cut[(size_t)k] = true;
    }
    for (int i = 2; i + 2 < n; ++i) {
        if (cut[(size_t)i] || cut[(size_t)i + 1] || cut[(size_t)i - 1]) continue;
        const float a = p.motion[(size_t)i - 1], m = p.motion[(size_t)i], b = p.motion[(size_t)i + 1], c = p.motion[(size_t)i + 2];
        // a stop: clear movement over two frames, then (almost) still; the hit is the last moving frame
        const bool stop = m >= 6.0f && a >= 0.5f * m && b <= 0.35f * m && c <= 0.5f * m;
        // (starts of movement are left out: a swing or a step-off rarely has its sound on one frame)
        if (!stop) continue;
        const double t = (double)i / p.fps;
        if (!out.empty() && t - out.back() < 0.2) continue;   // one event, not a burst of them
        out.push_back(t);
    }
    return out;
}

// every picture event and the transient nearest to it (within 6 frames); pictureAt: where the picture starts in the file
static SyncPairs pairUp(const std::vector<double>& events, const std::vector<double>& tr, double pictureAt, double fps) {
    SyncPairs r;
    const double frame = 1.0 / fps, reach = 6.0 * frame;
    std::map<int, int> votes;
    std::vector<SyncHint> all;
    for (double e : events) {
        const double t = e + pictureAt;
        auto it = std::lower_bound(tr.begin(), tr.end(), t);
        double best = 1e9;
        if (it != tr.end()) best = *it - t;
        if (it != tr.begin() && std::abs(*(it - 1) - t) < std::abs(best)) best = *(it - 1) - t;
        if (std::abs(best) > reach) continue;
        ++r.pairs;
        const double f = best / frame;
        if (std::abs(f) <= 1.0) ++r.inSync;
        ++votes[(int)std::lround(f)];
        all.push_back({ t, f });
    }
    // an offset most pairs share (at least 5 pairs, 60 % of them)
    for (auto& v : votes)
        if (v.first != 0 && r.pairs >= 5 && v.second * 10 >= r.pairs * 6) r.commonFrames = v.first;
    for (auto& h : all) if (std::abs(h.frames) >= 1.5 && r.hints.size() < 12) r.hints.push_back(h);
    return r;
}

std::vector<double> audioTransients(const Audio& a) {
    const std::vector<float> o = onsetEnvelope(a);
    std::vector<double> out;
    if (o.empty()) return out;
    double mean = 0; for (float x : o) mean += x; mean /= (double)o.size();
    double sd = 0; for (float x : o) sd += ((double)x - mean) * ((double)x - mean);
    sd = std::sqrt(sd / (double)o.size());
    const double thr = std::max(9.0, mean + 3.0 * sd);   // at least 9 dB up within 2 ms
    const size_t gap = (size_t)(0.080 / kSyncHopSec);
    for (size_t i = 1; i + 1 < o.size(); ++i) {
        if (o[i] < thr || o[i] < o[i - 1] || o[i] < o[i + 1]) continue;
        if (!out.empty() && (double)i * kSyncHopSec - out.back() < (double)gap * kSyncHopSec) continue;
        out.push_back((double)i * kSyncHopSec);
    }
    return out;
}

SyncResult analyzeSync(const Audio& sub, const PictureTrack* pic, double pictureAt, const Audio* ref) {
    SyncResult r;
    r.done = true;
    if (ref != nullptr && ref->length() > 0) { r.hasReference = true; r.offset = audioOffset(*ref, sub); }
    if (pic == nullptr || pic->empty()) return r;
    r.hasPicture = true;
    r.fps = pic->fps > 0 ? pic->fps : 25.0;
    r.popTime = findPop(sub);
    const double flash = findFlash(*pic);
    r.flashTime = flash >= 0 ? flash + pictureAt : -1.0;
    // hints: the cuts, and the movement inside the shots, each against the transients
    const std::vector<double> tr = audioTransients(sub);
    const SyncPairs cuts = pairUp(pictureEvents(*pic), tr, pictureAt, r.fps);
    r.pairs = cuts.pairs; r.inSync = cuts.inSync; r.commonFrames = cuts.commonFrames; r.hints = cuts.hints;
    r.content = pairUp(motionEvents(*pic), tr, pictureAt, r.fps);
    return r;
}

} // namespace mark
