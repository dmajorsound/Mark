#include "Music.h"
#include "Analysis.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace mark {

static constexpr double kPi = 3.14159265358979323846;

void fftRadix2(std::vector<float>& re, std::vector<float>& im) {
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; ++i) {   // bit reversal
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double a = -2.0 * kPi / (double)len;
        const float wr = (float)std::cos(a), wi = (float)std::sin(a);
        for (size_t i = 0; i < n; i += len) {
            float cr = 1.0f, ci = 0.0f;
            for (size_t k = 0; k < len / 2; ++k) {
                const size_t u = i + k, v = i + k + len / 2;
                const float tr = re[v] * cr - im[v] * ci, ti = re[v] * ci + im[v] * cr;
                re[v] = re[u] - tr; im[v] = im[u] - ti;
                re[u] += tr; im[u] += ti;
                const float nr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr; cr = nr;
            }
        }
    }
}

namespace {

constexpr int kN = 512, kHop = 128;

// normalised autocorrelation of x[from, to) at a lag (zero-mean over the window)
double autocorr(const std::vector<float>& x, size_t from, size_t to, double mean, size_t lag, double var) {
    if (to <= from + lag || var <= 0) return 0.0;
    double s = 0;
    for (size_t i = from; i + lag < to; ++i) s += (x[i] - mean) * (x[i + lag] - mean);
    return s / ((double)(to - from - lag) * var);
}

// best beat lag (frames, fractional) in a window, weighted towards 120 BPM (one octave either side); returns the
// normalised autocorrelation at that lag as confidence
double bestLag(const std::vector<float>& o, size_t from, size_t to, double fr, double& conf) {
    conf = 0.0;
    if (to <= from + 4) return 0.0;
    double mean = 0, var = 0;
    for (size_t i = from; i < to; ++i) mean += o[i];
    mean /= (double)(to - from);
    for (size_t i = from; i < to; ++i) var += (o[i] - mean) * (o[i] - mean);
    var /= (double)(to - from);
    if (var <= 1e-12) return 0.0;
    const size_t lo = (size_t)std::floor(60.0 * fr / 180.0), hi = (size_t)std::ceil(60.0 * fr / 60.0);
    std::vector<double> ac(hi + 2, 0.0);
    for (size_t l = lo - 1; l <= hi + 1 && l < ac.size(); ++l) ac[l] = autocorr(o, from, to, mean, l, var);
    double best = -1e9; size_t bl = 0;
    for (size_t l = lo; l <= hi; ++l) {
        const double bpm = 60.0 * fr / (double)l;
        const double w = std::exp(-0.5 * std::pow(std::log2(bpm / 120.0) / 1.0, 2.0));
        if (ac[l] * w > best) { best = ac[l] * w; bl = l; }
    }
    conf = std::max(0.0, ac[bl]);
    // parabolic peak for a fractional lag
    const double y0 = ac[bl - 1], y1 = ac[bl], y2 = ac[bl + 1], d = y0 - 2 * y1 + y2;
    const double off = std::fabs(d) > 1e-12 ? std::clamp(0.5 * (y0 - y2) / d, -0.5, 0.5) : 0.0;
    return (double)bl + off;
}

double rmsDb(const std::vector<std::vector<float>>& ch, size_t from, size_t to) {
    double s = 0; size_t n = 0;
    for (const auto& c : ch) for (size_t i = from; i < to && i < c.size(); ++i) { s += (double)c[i] * c[i]; ++n; }
    return n ? 10.0 * std::log10(s / (double)n + 1e-20) : -200.0;
}

} // namespace

MusicResult analyzeMusic(const Audio& a) {
    MusicResult r;
    const size_t len = (size_t)a.length();
    if (a.ch.empty() || len < (size_t)(a.sampleRate * 4.0)) { r.done = true; return r; }   // under 4 s: nothing to say
    // ---- mono mix (without the LFE), decimated by averaging to about 11-12 kHz ----
    const int D = std::max(1, (int)std::lround(a.sampleRate / 11025.0));
    const double fsd = a.sampleRate / D, fr = fsd / kHop;
    std::vector<int> use;
    for (int c = 0; c < a.channels(); ++c) if (!(a.channels() >= 6 && c == 3)) use.push_back(c);
    std::vector<float> m(len / (size_t)D);
    for (size_t i = 0; i < m.size(); ++i) {
        double s = 0;
        for (int c : use) for (int k = 0; k < D; ++k) s += a.ch[(size_t)c][i * (size_t)D + (size_t)k];
        m[i] = (float)(s / (double)(D * (int)use.size()));
    }
    // ---- onset strength: log spectral flux ----
    const size_t frames = m.size() >= (size_t)kN ? (m.size() - kN) / kHop + 1 : 0;
    std::vector<float> win(kN), re(kN), im(kN), prev(kN / 2 + 1, 0.0f), o(frames, 0.0f);
    for (int i = 0; i < kN; ++i) win[(size_t)i] = (float)(0.5 - 0.5 * std::cos(2.0 * kPi * i / kN));
    for (size_t f = 0; f < frames; ++f) {
        for (int i = 0; i < kN; ++i) { re[(size_t)i] = m[f * kHop + (size_t)i] * win[(size_t)i]; im[(size_t)i] = 0.0f; }
        fftRadix2(re, im);
        double flux = 0;
        for (int k = 1; k <= kN / 2; ++k) {
            const float mag = std::log1p(100.0f * std::sqrt(re[(size_t)k] * re[(size_t)k] + im[(size_t)k] * im[(size_t)k]));
            if (f > 0) flux += std::max(0.0f, mag - prev[(size_t)k]);
            prev[(size_t)k] = mag;
        }
        o[f] = (float)flux;
    }
    // remove the slow part (moving average over ~0.5 s), keep the rises, scale to unit spread
    {
        const size_t w = (size_t)std::max(1.0, fr * 0.25);
        std::vector<double> cs(frames + 1, 0.0);
        for (size_t i = 0; i < frames; ++i) cs[i + 1] = cs[i] + o[i];
        std::vector<float> h(frames);
        for (size_t i = 0; i < frames; ++i) {
            const size_t lo = i > w ? i - w : 0, hi = std::min(frames, i + w + 1);
            h[i] = std::max(0.0f, o[i] - (float)((cs[hi] - cs[lo]) / (double)(hi - lo)));
        }
        double sd = 0; for (float x : h) sd += (double)x * x;
        sd = std::sqrt(sd / std::max<size_t>(1, frames));
        if (sd < 2.0) { r.done = true; return r; }   // no onsets worth the name (a held tone, room tone, silence)
        for (size_t i = 0; i < frames; ++i) o[i] = sd > 1e-12 ? (float)(h[i] / sd) : 0.0f;
    }
    // ---- tempo per window (12 s, every 3 s): steady passages and their beat period ----
    const size_t wlen = (size_t)(12.0 * fr), wstep = (size_t)(3.0 * fr);
    struct Win { size_t from, to; double lag, conf; };
    std::vector<Win> wins;
    if (frames <= wlen) { double c; const double l = bestLag(o, 0, frames, fr, c); wins.push_back({ 0, frames, l, c }); }
    else for (size_t s = 0; s + wlen / 2 < frames; s += wstep) {
        const size_t e = std::min(frames, s + wlen);
        double c; const double l = bestLag(o, s, e, fr, c);
        wins.push_back({ s, e, l, c });
        if (e == frames) break;
    }
    constexpr double kSteady = 0.25;
    std::vector<double> steadyLags;
    for (const auto& w : wins) if (w.conf >= kSteady) steadyLags.push_back(w.lag);
    const double steadyShare = wins.empty() ? 0.0 : (double)steadyLags.size() / (double)wins.size();
    r.done = true;
    if (steadyLags.empty()) return r;
    std::nth_element(steadyLags.begin(), steadyLags.begin() + (long)steadyLags.size() / 2, steadyLags.end());
    const double P = steadyLags[steadyLags.size() / 2];   // beat period in frames
    r.bpm = 60.0 * fr / P;
    { double c; bestLag(o, 0, frames, fr, c); r.confidence = c; }
    r.rhythmic = steadyShare >= 0.6;
    // a frame's window confidence (the best of the windows covering it)
    auto steadyAt = [&](size_t f) {
        double c = 0;
        for (const auto& w : wins) if (f >= w.from && f < w.to && std::fabs(w.lag - P) < 0.08 * P) c = std::max(c, w.conf);
        return c >= kSteady;
    };
    // ---- beats: dynamic programming (Ellis 2007) ----
    const double alpha = 200.0;
    std::vector<double> score(frames, 0.0);
    std::vector<long> from(frames, -1);
    const long pMin = (long)std::round(P * 0.5), pMax = (long)std::round(P * 2.0);
    for (long t = 0; t < (long)frames; ++t) {
        double best = 0; long arg = -1;
        for (long tau = t - pMax; tau <= t - pMin; ++tau) {
            if (tau < 0) continue;
            const double lr = std::log((double)(t - tau) / P);
            const double s = score[(size_t)tau] - alpha * lr * lr;
            if (arg < 0 || s > best) { best = s; arg = tau; }
        }
        score[(size_t)t] = o[(size_t)t] + (arg >= 0 ? std::max(0.0, best) : 0.0);
        from[(size_t)t] = arg >= 0 && best > 0 ? arg : -1;
    }
    long t = (long)frames - 1;
    { double best = -1; for (long k = std::max(0L, (long)frames - (long)std::round(P)); k < (long)frames; ++k) if (score[(size_t)k] > best) { best = score[(size_t)k]; t = k; } }
    std::vector<long> beats;
    for (; t >= 0; t = from[(size_t)t]) beats.push_back(t);
    std::reverse(beats.begin(), beats.end());
    // refine each beat to the centre of its frame (+ half the window) in seconds
    const double frameSec = 1.0 / fr, offset = (kN / 2.0) / fsd - 0.5 * frameSec;
    for (long b : beats) r.beatTimes.push_back((double)b * frameSec + offset);
    const double dur = (double)len / a.sampleRate;
    r.beats = (int)std::lround(dur / (P * frameSec));
    // ---- beat jumps: a run of 1-3 intervals off the period between regular, steady beats ----
    // (the beat tracker often spreads a jump over two beats: 130 ms early becomes 2 x 65 ms)
    const int ctx = 4;
    auto ratio = [&](size_t i) { return (double)(beats[i] - beats[i - 1]) / P; };   // interval ending at beat i
    for (size_t i = (size_t)ctx + 1; i + (size_t)ctx < beats.size(); ++i) {
        if (std::fabs(ratio(i) - 1.0) <= 0.06) continue;
        size_t j = i;   // the run of irregular intervals i..j
        while (j + 1 < beats.size() && j - i < 2 && std::fabs(ratio(j + 1) - 1.0) > 0.06) ++j;
        if (j + (size_t)ctx >= beats.size()) break;
        double sum = 0; for (size_t k = i; k <= j; ++k) sum += ratio(k);
        const double whole = std::max(1.0, std::round(sum));   // a skipped beat (whole periods) is no jump
        bool regular = true;
        for (int k = 0; k < ctx && regular; ++k)
            if (std::fabs(ratio(i - 1 - (size_t)k) - 1.0) > 0.06 || std::fabs(ratio(j + 1 + (size_t)k) - 1.0) > 0.06) regular = false;
        const double shift = (sum - whole) * P * frameSec * 1000.0;   // + the beat comes late, - early
        if (regular && std::fabs(sum - whole) > 0.12 && steadyAt((size_t)beats[i - 1]) && steadyAt((size_t)beats[j])) {
            // the beats on both sides sit on real onsets (not a quiet passage the grid runs through)
            double on = 0;
            for (int k = 1; k <= ctx; ++k) on += o[(size_t)beats[i - 1 - (size_t)k]] + o[(size_t)beats[j + (size_t)k]];
            if (on / (2.0 * ctx) >= 1.0) {
                MusicHit h; h.kind = MusicHit::Kind::BeatJump;
                h.time = 0.5 * (r.beatTimes[i - 1] + r.beatTimes[j]);
                h.value = shift;
                r.hits.push_back(h);
            }
        }
        i = j;
    }
    // ---- the loop seam ----
    const size_t edge = std::min(len / 4, (size_t)(1.0 * a.sampleRate));   // the level over 1 s on each side
    r.seamLevelDb = rmsDb(a.ch, len - edge, len) - rmsDb(a.ch, 0, edge);
    bool seamClick = false;
    {
        // the step from the last sample to the first, against the typical step just before the end. A loud start
        // (a drum hit on the one) masks a step, so the step must also stand out against the start's own steps.
        const size_t near = std::max<size_t>(8, (size_t)(0.02 * a.sampleRate));
        double step = 0, endTyp = 0, startTyp = 0;
        for (const auto& c : a.ch) {
            step = std::max(step, (double)std::fabs(c[0] - c[len - 1]));
            double e = 0, b = 0;
            for (size_t i = 1; i < near; ++i) {
                e += (double)(c[len - 1 - i] - c[len - 2 - i]) * (c[len - 1 - i] - c[len - 2 - i]);
                b += (double)(c[i] - c[i - 1]) * (c[i] - c[i - 1]);
            }
            endTyp = std::max(endTyp, std::sqrt(e / (double)(near - 1)));
            startTyp = std::max(startTyp, std::sqrt(b / (double)(near - 1)));
        }
        r.seamStepDb = step > 1e-5 ? 20.0 * std::log10(step / (endTyp + 1e-9)) : -120.0;
        seamClick = r.seamStepDb > 12.0 && step > 2.0 * startTyp && step > 0.05;
    }
    if (beats.size() >= 8) {
        // the grid of the last 8 beats, run on past the end and wrapped to the start, against the first 8 beats' grid
        auto fit = [&](size_t i0, double& t0, double& per) {
            double sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (size_t k = 0; k < 8; ++k) { const double x = (double)k, y = r.beatTimes[i0 + k]; sx += x; sy += y; sxx += x * x; sxy += x * y; }
            per = (8 * sxy - sx * sy) / (8 * sxx - sx * sx);
            t0 = (sy - per * sx) / 8.0;
        };
        double e0, ep, s0, sp;
        fit(beats.size() - 8, e0, ep);
        fit(0, s0, sp);
        const double per = 0.5 * (ep + sp);
        const double lastBeat = e0 + 7 * ep;
        const double nextAfterEnd = lastBeat + per * std::max(1.0, std::ceil((dur - lastBeat) / per - 0.5));
        const double firstPhase = std::fmod(s0, per) < 0 ? std::fmod(s0, per) + per : std::fmod(s0, per);
        double shift = firstPhase - (nextAfterEnd - dur);   // + the first beat comes late after the seam
        while (shift > per / 2) shift -= per;
        while (shift <= -per / 2) shift += per;
        r.loopShiftMs = shift * 1000.0;
    }
    if (r.rhythmic) {
        const double tEnd = std::max(0.0, dur - 1.0);
        if (std::fabs(r.loopShiftMs) > 30.0) { MusicHit h; h.kind = MusicHit::Kind::LoopBeat; h.time = tEnd; h.value = r.loopShiftMs; r.hits.push_back(h); }
        if (seamClick) { MusicHit h; h.kind = MusicHit::Kind::LoopClick; h.time = tEnd; h.value = r.seamStepDb; r.hits.push_back(h); }
        if (std::fabs(r.seamLevelDb) > 6.0) { MusicHit h; h.kind = MusicHit::Kind::LoopLevel; h.time = tEnd; h.value = r.seamLevelDb; r.hits.push_back(h); }
    }
    return r;
}

} // namespace mark
