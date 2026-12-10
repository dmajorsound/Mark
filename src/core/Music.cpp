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
    std::vector<float> win(kN), re(kN), im(kN), prev(kN / 2 + 1, 0.0f), o(frames, 0.0f), lev(frames, 0.0f);   // lev: the level per frame (for the accents)
    for (int i = 0; i < kN; ++i) win[(size_t)i] = (float)(0.5 - 0.5 * std::cos(2.0 * kPi * i / kN));
    for (size_t f = 0; f < frames; ++f) {
        double en = 0;
        for (int i = 0; i < kN; ++i) { re[(size_t)i] = m[f * kHop + (size_t)i] * win[(size_t)i]; im[(size_t)i] = 0.0f; en += (double)re[(size_t)i] * re[(size_t)i]; }
        lev[f] = (float)std::sqrt(en / kN);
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
    // ---- the beat pattern before and after a place: where a cut moves it ----
    // The onsets of four beats are folded into one beat (48 steps): the pattern of that passage, whatever it is made
    // of (kick on the beat, hats in between ...). The pattern after a cut off the beat is the same one, moved; the
    // circular cross-correlation says by how much. A tempo a little off P moves it slowly and evenly: that drift is
    // measured on both sides (two windows each) and taken off, so only the jump is left.
    const double twoPi = 2.0 * kPi;
    constexpr int K = 48;
    struct Prof { float v[K]; bool ok; };
    // frames [from, to), counted from `shift` (the start after a loop's seam is counted on from the end)
    auto profile = [&](long from, long to, double shiftFrames) {
        Prof pr; for (float& x : pr.v) x = 0.0f;
        from = std::max(0L, from); to = std::min((long)frames, to);
        double sum = 0;
        for (long n = from; n < to; ++n) {
            double ph = std::fmod(((double)n + shiftFrames) / P, 1.0); if (ph < 0) ph += 1.0;
            const double x = ph * K; const int i0 = (int)x % K; const float f = (float)(x - std::floor(x));
            pr.v[i0] += o[(size_t)n] * (1.0f - f); pr.v[(i0 + 1) % K] += o[(size_t)n] * f;
            sum += o[(size_t)n];
        }
        // zero mean, unit length; a flat pattern (no beat in it) is no use
        double mean = 0; for (float x : pr.v) mean += x; mean /= K;
        double e = 0; for (float& x : pr.v) { x -= (float)mean; e += (double)x * x; }
        pr.ok = to - from >= (long)(2.0 * P) && sum > 0 && e > 1e-9 && std::sqrt(e / K) > 0.6 * mean;
        if (pr.ok) { const float g = (float)(1.0 / std::sqrt(e)); for (float& x : pr.v) x *= g; }
        return pr;
    };
    // how far b's pattern sits after a's (in beats, -0.5..0.5) and how alike the two are there (0..1)
    auto moved = [&](const Prof& a, const Prof& b, double& alike) {
        double c[K]; double best = -2;
        for (int k = 0; k < K; ++k) { double x = 0; for (int j = 0; j < K; ++j) x += (double)a.v[j] * b.v[(j + k) % K]; c[k] = x; best = std::max(best, x); }
        // of the peaks about as good as the best, the smallest move (a pattern with hats in between fits twice)
        int arg = 0; double argDist = 1e9;
        for (int k = 0; k < K; ++k) {
            if (c[k] < best - 0.05 || c[k] < c[(k + K - 1) % K] || c[k] < c[(k + 1) % K]) continue;
            const double d = std::min(k, K - k);
            if (d < argDist) { argDist = d; arg = k; }
        }
        const double y0 = c[(arg + K - 1) % K], y1 = c[arg], y2 = c[(arg + 1) % K], den = y0 - 2 * y1 + y2;
        const double frac = std::fabs(den) > 1e-12 ? std::clamp(0.5 * (y0 - y2) / den, -0.5, 0.5) : 0.0;
        double sh = ((double)arg + frac) / K; if (sh > 0.5) sh -= 1.0;
        alike = y1;
        return sh;
    };
    struct Ph { double re, im, coh; };
    auto turn = [](const Ph& a, const Ph& b) { return std::atan2(b.im * a.re - b.re * a.im, b.re * a.re + b.im * a.im); };   // angle of b against a
    const long W = (long)std::lround(4.0 * P);   // four beats per window, four windows around a place
    const double kAlike = 0.55, accuracy = 1000.0 / fr;   // one step of the onset analysis
    {
        struct Cand { long t; double shift, q; };
        std::vector<Cand> cands;
        for (long t = 2 * W; t + 2 * W <= (long)frames; t += 2) {
            if (!steadyAt((size_t)(t - W)) || !steadyAt((size_t)std::min((long)frames - 1, t + W))) continue;
            const Prof a = profile(t - 2 * W, t - W, 0), b = profile(t - W, t, 0), c = profile(t, t + W, 0), d = profile(t + W, t + 2 * W, 0);
            if (!(a.ok && b.ok && c.ok && d.ok)) continue;
            double q1, q2, q3;
            const double before = moved(a, b, q1), jumpRaw = moved(b, c, q2), after = moved(c, d, q3);
            if (std::min(q1, std::min(q2, q3)) < kAlike) continue;
            // the beat runs evenly on both sides (a slow drift at most): the jump sits right here, not inside a window
            if (std::fabs(before) > 0.05 || std::fabs(after) > 0.05) continue;
            double shift = jumpRaw - 0.5 * (before + after);   // in beats: + the beat comes late after the cut
            if (shift > 0.5) shift -= 1.0; if (shift <= -0.5) shift += 1.0;
            if (std::fabs(shift) < 0.08) continue;
            cands.push_back({ t, shift, std::min(q1, std::min(q2, q3)) });
        }
        // the clearest place of each group (the windows are purest right at the cut); 8 beats apart at least
        // the places around one cut form a run: its middle is the cut, the shift the median of the run
        std::vector<Cand> picked;
        for (size_t i = 0; i < cands.size();) {
            size_t j = i;
            while (j + 1 < cands.size() && cands[j + 1].t - cands[j].t <= W / 2) ++j;
            std::vector<double> sh; for (size_t k = i; k <= j; ++k) sh.push_back(cands[k].shift);
            std::nth_element(sh.begin(), sh.begin() + (long)sh.size() / 2, sh.end());
            if (j - i + 1 >= 3) picked.push_back({ (cands[i].t + cands[j].t) / 2, sh[sh.size() / 2], 1.0 });   // a single stray place is no cut
            i = j + 1;
        }
        for (const auto& c : picked) {
            MusicHit h; h.kind = MusicHit::Kind::BeatJump;
            h.time = (double)c.t * frameSec + offset;
            h.share = c.shift;
            h.value = c.shift * P * frameSec * 1000.0;
            h.accuracyMs = accuracy;
            r.hits.push_back(h);
        }
        // ---- the bar: accents every 4 (or 3) beats; a cut on the beat that moves the downbeat ----
        // the accent of every beat: the level right at it. A bar shows as the same accent pattern every 4 (or 3) beats.
        std::vector<double> acc(beats.size(), 0.0);
        for (size_t i = 0; i < beats.size(); ++i)
            for (long n = std::max(0L, beats[i] - 1); n <= std::min((long)frames - 1, beats[i] + 3); ++n) acc[i] = std::max(acc[i], (double)lev[(size_t)n]);
        auto accentCorr = [&](size_t lag) {
            if (acc.size() < lag + 8) return 0.0;
            double mean = 0; for (double x : acc) mean += x; mean /= (double)acc.size();
            double num = 0, den = 0;
            for (size_t i = 0; i < acc.size(); ++i) { den += (acc[i] - mean) * (acc[i] - mean); if (i + lag < acc.size()) num += (acc[i] - mean) * (acc[i + lag] - mean); }
            return den > 1e-12 ? num / den : 0.0;
        };
        if (r.rhythmic) {
            const double c4 = accentCorr(4), c3 = accentCorr(3);
            if (std::max(c4, c3) >= 0.3) r.beatsPerBar = c4 >= c3 ? 4 : 3;
        }
        if (r.beatsPerBar > 0) {
            const int m = r.beatsPerBar;
            const long span = 2L * m;   // two bars on each side
            // the accent pattern of the beats [from, from + span), by their place in the bar counted from beat `origin`
            auto barPattern = [&](long from, long origin, std::vector<double>& pat) {
                pat.assign((size_t)m, 0.0);
                for (long j = from; j < from + span; ++j) pat[(size_t)((((j - origin) % m) + m) % m)] += acc[(size_t)j];
                double mean = 0; for (double x : pat) mean += x; mean /= m;
                double e = 0; for (double& x : pat) { x -= mean; e += x * x; }
                if (e < 1e-12 || std::sqrt(e / m) < 0.05 * mean) return false;   // no accent to speak of
                for (double& x : pat) x /= std::sqrt(e);
                return true;
            };
            struct BarCand { long i; int beats; double q; };
            std::vector<BarCand> bc;
            std::vector<double> pa, pb;
            for (long i = span; i + span <= (long)beats.size(); ++i) {
                bool nearJump = false;
                for (const auto& k : picked) if (std::labs(k.t - beats[(size_t)i]) < 2 * W) nearJump = true;   // off the beat anyway: said above
                if (nearJump || !steadyAt((size_t)beats[(size_t)(i - m)]) || !steadyAt((size_t)beats[(size_t)(i + m - 1)])) continue;
                if (!barPattern(i - span, i, pa) || !barPattern(i, i, pb)) continue;
                double c0 = 0, best = -2; int arg = 0;
                for (int k = 0; k < m; ++k) {
                    double c = 0; for (int p2 = 0; p2 < m; ++p2) c += pa[(size_t)p2] * pb[(size_t)((p2 + k) % m)];
                    if (k == 0) c0 = c;
                    if (c > best) { best = c; arg = k; }
                }
                if (arg == 0 || best < 0.8 || c0 > 0.3) continue;
                bc.push_back({ i, arg > m / 2 ? arg - m : arg, best });
            }
            // one hint per place: the clearest of a run
            for (size_t i = 0; i < bc.size();) {
                size_t j = i, top = i;
                while (j + 1 < bc.size() && bc[j + 1].i - bc[j].i <= m) { ++j; if (bc[j].q > bc[top].q) top = j; }
                MusicHit h; h.kind = MusicHit::Kind::BarJump; h.time = r.beatTimes[(size_t)((bc[i].i + bc[j].i) / 2)]; h.value = bc[top].beats; r.hits.push_back(h);   // the middle of the run
                i = j + 1;
            }
        }
        std::sort(r.hits.begin(), r.hits.end(), [](const MusicHit& x, const MusicHit& y) { return x.time < y.time; });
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
    // the beats of the end, run on over the seam, against the beats of the start: the same phase measure as for a cut,
    // with the start placed after the end (frame index = the file's length in frames + its own index)
    double loopShare = 0.0;
    {
        const double seam = (dur - offset) / frameSec - (double)frames;   // the start's first frame sits this far after the last frame + 1
        const long Wl = std::min((long)std::lround(4.0 * P), (long)frames / 4);
        if (Wl >= (long)std::lround(2.0 * P)) {
            const double on = (double)frames + seam;   // the start, counted on from the end
            const Prof e1 = profile((long)frames - 2 * Wl, (long)frames - Wl, 0), e2 = profile((long)frames - Wl, (long)frames, 0);
            const Prof s1 = profile(0, Wl, on), s2 = profile(Wl, 2 * Wl, on);
            if (e1.ok && e2.ok && s1.ok && s2.ok) {
                double q1, q2, q3;
                const double before = moved(e1, e2, q1), jumpRaw = moved(e2, s1, q2), after = moved(s1, s2, q3);
                if (std::min(q1, std::min(q2, q3)) >= 0.45) {
                    loopShare = jumpRaw - 0.5 * (before + after);
                    if (loopShare > 0.5) loopShare -= 1.0; if (loopShare <= -0.5) loopShare += 1.0;
                    r.loopShiftMs = loopShare * P * frameSec * 1000.0;
                }
            }
        }
        r.loopBeats = dur / (P * frameSec);
    }
    if (r.rhythmic) {
        const double tEnd = std::max(0.0, dur - 1.0);
        if (std::fabs(r.loopShiftMs) > 30.0 && std::fabs(loopShare) > 0.05) { MusicHit h; h.kind = MusicHit::Kind::LoopBeat; h.time = tEnd; h.value = r.loopShiftMs; h.share = loopShare; h.accuracyMs = 1000.0 / fr; r.hits.push_back(h); }
        // on the beat, but not whole bars: the downbeat moves with every round
        else if (r.beatsPerBar > 0) {
            const long nb = std::lround(r.loopBeats);
            if (nb >= 2 * r.beatsPerBar && nb % r.beatsPerBar != 0) { MusicHit h; h.kind = MusicHit::Kind::LoopBars; h.time = tEnd; h.value = (double)nb; r.hits.push_back(h); }
        }
        if (seamClick) { MusicHit h; h.kind = MusicHit::Kind::LoopClick; h.time = tEnd; h.value = r.seamStepDb; r.hits.push_back(h); }
        if (std::fabs(r.seamLevelDb) > 6.0) { MusicHit h; h.kind = MusicHit::Kind::LoopLevel; h.time = tEnd; h.value = r.seamLevelDb; r.hits.push_back(h); }
    }
    return r;
}

} // namespace mark
