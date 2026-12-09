#include "Analysis.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mark {

static constexpr double kPi = 3.14159265358979323846;
static constexpr double kSilent = -1e9;

double gainToDb(double g) { return g > 1e-12 ? 20.0 * std::log10(g) : kSilent; }

static double energyToLufs(double z) { return z > 1e-15 ? -0.691 + 10.0 * std::log10(z) : kSilent; }

// ---------------------------------------------------------------------------------------------------------------------
// K-weighting (ITU-R BS.1770-4), the two biquads for any sample rate (the coefficients of the standard at 48 kHz come out
// exactly; the analog prototypes are the ones libebur128 uses).
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline double run(double x) {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

static void kWeighting(double fs, Biquad& shelf, Biquad& hp) {
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan(kPi * f0 / fs), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
        shelf.b1 = 2.0 * (K * K - Vh) / a0;
        shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
        shelf.a1 = 2.0 * (K * K - 1.0) / a0;
        shelf.a2 = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan(kPi * f0 / fs), a0 = 1.0 + K / Q + K * K;
        hp.b0 = 1.0; hp.b1 = -2.0; hp.b2 = 1.0;
        hp.a1 = 2.0 * (K * K - 1.0) / a0;
        hp.a2 = (1.0 - K / Q + K * K) / a0;
    }
}

// channel weights: L R C = 1, surrounds 1.41 (+1.5 dB), LFE not counted
static double channelWeight(int c, int n) {
    if (n == 6 || n == 8) { if (c == 3) return 0.0; if (c >= 4) return 1.41; }   // 5.1 and 7.1 (L R C LFE Ls Rs [Lrs Rrs])
    if (n == 5 && c >= 3) return 1.41;
    return 1.0;
}

// ---------------------------------------------------------------------------------------------------------------------
// True peak: polyphase interpolation (4x up to 48 kHz, 2x up to 96 kHz), Kaiser-windowed sinc, 16 taps per phase.
static double besselI0(double x) {
    double s = 1.0, t = 1.0;
    for (int k = 1; k < 40; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; if (t < 1e-12 * s) break; }
    return s;
}

struct TruePeakFilter {
    int factor = 1, taps = 16;
    std::vector<double> h;   // factor * taps
    explicit TruePeakFilter(double fs) {
        factor = fs <= 50000.0 ? 4 : (fs <= 100000.0 ? 2 : 1);
        if (factor == 1) return;
        const int L = factor * taps;
        const double beta = 6.0, centre = L / 2.0;
        h.resize((size_t)L);
        for (int m = 0; m < L; ++m) {
            const double x = (m - centre) / factor;
            const double sinc = std::fabs(x) < 1e-12 ? 1.0 : std::sin(kPi * x) / (kPi * x);
            const double r = (m - centre) / centre;
            const double w = std::fabs(r) <= 1.0 ? besselI0(beta * std::sqrt(1.0 - r * r)) / besselI0(beta) : 0.0;
            h[(size_t)m] = sinc * w;
        }
        // each phase sums to exactly 1 (DC passes unchanged)
        for (int p = 0; p < factor; ++p) {
            double s = 0; for (int k = 0; k < taps; ++k) s += h[(size_t)(p + k * factor)];
            if (std::fabs(s) > 1e-9) for (int k = 0; k < taps; ++k) h[(size_t)(p + k * factor)] /= s;
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------------
static void group(std::vector<Event>& out, Event::Kind kind, const std::vector<std::pair<double, double>>& hits,
                  double joinGap, bool takeMax) {
    // hits: (time, value), sorted by time
    size_t i = 0;
    while (i < hits.size()) {
        Event e { kind, hits[i].first, hits[i].first, hits[i].second, 1 };
        size_t j = i + 1;
        while (j < hits.size() && hits[j].first - e.end <= joinGap) {
            e.end = hits[j].first;
            e.value = takeMax ? std::max(e.value, hits[j].second) : std::min(e.value, hits[j].second);
            ++e.count; ++j;
        }
        out.push_back(e);
        i = j;
    }
}

Report analyze(const Audio& a) {
    Report r;
    r.sampleRate = a.sampleRate;
    r.channels = a.channels();
    r.bitsPerSample = a.bitsPerSample;
    r.lossy = a.lossy;
    r.lengthSamples = a.length();
    r.durationSec = a.sampleRate > 0 ? (double)r.lengthSamples / a.sampleRate : 0.0;
    const int nc = r.channels;
    const int64_t n = r.lengthSamples;
    if (nc == 0 || n == 0 || a.sampleRate <= 0) return r;
    const double fs = a.sampleRate;

    // ---- loudness: K-weighted energy per 100 ms sub-block ----
    const int64_t sub = std::max<int64_t>(1, (int64_t)std::llround(fs * 0.1));
    const int64_t nSub = n / sub;
    std::vector<double> subE((size_t)nSub, 0.0);
    for (int c = 0; c < nc; ++c) {
        const double w = channelWeight(c, nc);
        if (w == 0.0) continue;
        Biquad s, h; kWeighting(fs, s, h);
        const float* x = a.ch[(size_t)c].data();
        for (int64_t k = 0; k < nSub; ++k) {
            double acc = 0;
            for (int64_t i = k * sub, e = i + sub; i < e; ++i) { const double y = h.run(s.run(x[i])); acc += y * y; }
            subE[(size_t)k] += w * acc;
        }
    }
    // momentary blocks (400 ms, 75 % overlap) -> integrated
    std::vector<double> blockZ;
    for (int64_t k = 0; k + 4 <= nSub; ++k)
        blockZ.push_back((subE[(size_t)k] + subE[(size_t)k + 1] + subE[(size_t)k + 2] + subE[(size_t)k + 3]) / (4.0 * (double)sub));
    for (double z : blockZ) r.maxMomentaryLufs = std::max(r.maxMomentaryLufs, energyToLufs(z));
    {
        double sum = 0; int cnt = 0;
        for (double z : blockZ) if (energyToLufs(z) > -70.0) { sum += z; ++cnt; }
        if (cnt > 0) {
            const double rel = energyToLufs(sum / cnt) - 10.0;
            double s2 = 0; int c2 = 0;
            for (double z : blockZ) { const double l = energyToLufs(z); if (l > -70.0 && l > rel) { s2 += z; ++c2; } }
            if (c2 > 0) r.integratedLufs = energyToLufs(s2 / c2);
        }
    }
    // short-term (3 s every 100 ms) -> max short-term, loudness range (EBU Tech 3342)
    std::vector<double> stZ;
    for (int64_t k = 0; k + 30 <= nSub; ++k) {
        double s = 0; for (int i = 0; i < 30; ++i) s += subE[(size_t)(k + i)];
        stZ.push_back(s / (30.0 * (double)sub));
    }
    // silence at the start and at the end: before the first / after the last sample above -60 dBFS
    {
        const float thr = 0.001f;
        const int64_t n = a.length();
        int64_t first = n, last = -1;
        for (const auto& c : a.ch) {
            for (int64_t i = 0; i < std::min(first, n); ++i) if (std::abs(c[(size_t)i]) > thr) { first = i; break; }
            for (int64_t i = n - 1; i > last; --i) if (std::abs(c[(size_t)i]) > thr) { last = i; break; }
        }
        if (last >= first && a.sampleRate > 0) { r.headSilenceSec = (double)first / a.sampleRate; r.tailSilenceSec = (double)(n - 1 - last) / a.sampleRate; }
        else if (a.sampleRate > 0) r.headSilenceSec = r.tailSilenceSec = (double)n / a.sampleRate;
    }
    r.shortTerm.reserve(stZ.size());
    for (double z : stZ) { const double l = energyToLufs(z); r.shortTerm.push_back((float)std::max(l, -200.0)); r.maxShortTermLufs = std::max(r.maxShortTermLufs, l); }
    {
        double sum = 0; int cnt = 0;
        for (double z : stZ) if (energyToLufs(z) > -70.0) { sum += z; ++cnt; }
        if (cnt > 0) {
            const double rel = energyToLufs(sum / cnt) - 20.0;
            std::vector<double> ls;
            for (double z : stZ) { const double l = energyToLufs(z); if (l > -70.0 && l > rel) ls.push_back(l); }
            if (ls.size() >= 2) {
                std::sort(ls.begin(), ls.end());
                auto pct = [&](double p) { return ls[(size_t)std::llround(p * (double)(ls.size() - 1))]; };
                r.loudnessRangeLu = pct(0.95) - pct(0.10);
            }
        }
    }

    // ---- peaks, clipping, true peak per 10 ms ----
    const int64_t frame = std::max<int64_t>(1, (int64_t)std::llround(fs * 0.01));
    const int64_t nFrames = (n + frame - 1) / frame;
    std::vector<float> tp((size_t)nFrames, 0.0f), absMax((size_t)nFrames, 0.0f);
    TruePeakFilter tpf(fs);
    std::vector<std::pair<double, double>> clipHits;
    double samplePeak = 0.0;
    std::vector<double> chPeak((size_t)nc, 0.0);
    for (int c = 0; c < nc; ++c) {
        const float* x = a.ch[(size_t)c].data();
        int run = 0;
        for (int64_t i = 0; i < n; ++i) {
            const float v = std::fabs(x[i]);
            float& am = absMax[(size_t)(i / frame)]; if (v > am) am = v;
            if (v > chPeak[(size_t)c]) chPeak[(size_t)c] = v;
            if (v >= 0.99995f) { if (++run == 3) clipHits.push_back({ (double)(i - 2) / fs, 0.0 }); }
            else run = 0;
        }
        samplePeak = std::max(samplePeak, chPeak[(size_t)c]);
        if (tpf.factor == 1) {
            for (int64_t f = 0; f < nFrames; ++f) tp[(size_t)f] = std::max(tp[(size_t)f], absMax[(size_t)f]);
        } else {
            const int T = tpf.taps, F = tpf.factor;
            const double* h = tpf.h.data();
            for (int64_t i = 0; i < n; ++i) {
                float best = std::fabs(x[i]);
                for (int p = 1; p < F; ++p) {
                    double y = 0;
                    for (int k = 0; k < T; ++k) { const int64_t j = i - k; if (j >= 0) y += x[j] * h[p + k * F]; }
                    best = std::max(best, (float)std::fabs(y));
                }
                // (the interpolated value sits about T/2 samples late: 0.1 ms, far below the 10 ms frame)
                float& t = tp[(size_t)(i / frame)]; if (best > t) t = best;
            }
        }
    }
    std::sort(clipHits.begin(), clipHits.end());
    // the same place in several channels is one place
    {
        std::vector<std::pair<double, double>> u;
        for (const auto& h : clipHits) if (u.empty() || h.first - u.back().first > 0.001) u.push_back(h);
        clipHits.swap(u);
    }
    r.clippedRuns = (int)clipHits.size();
    group(r.events, Event::Kind::Clipping, clipHits, 0.5, true);
    r.samplePeakDbfs = gainToDb(samplePeak);
    float tpMax = 0.0f;
    r.truePeak10ms.resize((size_t)nFrames);
    for (int64_t f = 0; f < nFrames; ++f) { tpMax = std::max(tpMax, tp[(size_t)f]); r.truePeak10ms[(size_t)f] = (float)std::max(gainToDb(tp[(size_t)f]), -200.0); }
    r.truePeakDbtp = gainToDb(std::max<double>(tpMax, samplePeak));

    // ---- silence gaps inside the programme (digital silence >= 0.5 s, not at the very start or end) ----
    {
        int64_t first = -1, last = -1;
        for (int64_t f = 0; f < nFrames; ++f) if (absMax[(size_t)f] >= 1e-6f) { if (first < 0) first = f; last = f; }
        if (first >= 0) {
            int64_t runStart = -1;
            for (int64_t f = first; f <= last + 1; ++f) {
                const bool silent = f <= last && absMax[(size_t)f] < 1e-6f;
                if (silent && runStart < 0) runStart = f;
                if (!silent && runStart >= 0) {
                    const double t0 = (double)(runStart * frame) / fs, t1 = (double)(f * frame) / fs;
                    if (t1 - t0 >= 0.5) r.events.push_back({ Event::Kind::SilenceGap, t0, t1, t1 - t0, 1 });
                    runStart = -1;
                }
            }
        }
    }

    // ---- stereo: identical channels, silent channel, correlation, out-of-phase passages ----
    if (nc >= 2) {
        for (int c = 0; c < nc; ++c) {
            if (chPeak[(size_t)c] >= 1e-6) continue;
            for (int o = 0; o < nc; ++o) if (o != c && chPeak[(size_t)o] > 1e-3) { r.silentChannel = c; break; }
            if (r.silentChannel >= 0) break;
        }
        const float* L = a.ch[0].data();
        const float* R = a.ch[1].data();
        double sll = 0, srr = 0, slr = 0, sdd = 0;
        const int64_t win = sub;   // 100 ms
        std::vector<std::pair<double, double>> phaseHits;
        for (int64_t k = 0; k * win < n; ++k) {
            double ll = 0, rr = 0, lr = 0;
            for (int64_t i = k * win, e = std::min(n, i + win); i < e; ++i) {
                const double l = L[i], q = R[i];
                ll += l * l; rr += q * q; lr += l * q; sdd += (l - q) * (l - q);
            }
            sll += ll; srr += rr; slr += lr;
            const double cnt = (double)(std::min(n, k * win + win) - k * win);
            const double rms = std::sqrt((ll + rr) / (2.0 * cnt));
            if (rms > 0.00316 && ll > 0 && rr > 0) {   // above -50 dBFS
                const double corr = lr / std::sqrt(ll * rr);
                if (corr < -0.3) phaseHits.push_back({ (double)(k * win) / fs, corr });
            }
        }
        r.correlation = (sll > 0 && srr > 0) ? slr / std::sqrt(sll * srr) : 1.0;
        // identical: the difference is at least 60 dB below the signal (MP3 joint stereo leaves tiny differences)
        r.identicalChannels = sll > 0 && sdd <= 1e-6 * sll;
        // out of phase for at least 0.5 s (5 windows, gaps under 0.3 s join)
        std::vector<Event> ph;
        group(ph, Event::Kind::OutOfPhase, phaseHits, 0.3, false);
        for (auto& e : ph) { e.end += 0.1; if (e.end - e.start >= 0.5) r.events.push_back(e); }
    }

    // ---- 5.1: per-channel peaks, the LFE above 150 Hz, the ITU stereo downmix ----
    r.tcStartSec = a.tcStartSec;
    {
        const DataStream ds = findSmpte337(a);
        r.dataPair = ds.pair; r.dataBits = ds.bits; r.dataType = ds.type;
    }
    r.dolbyE = a.dolbyE;
    r.layout = a.layout; r.detectedOrder = a.detectedOrder; r.splitMissing = a.splitMissing;
    r.splitLengthMismatch = a.splitLengthMismatch; r.splitFiles = a.splitFiles;
    for (int c = 0; c < std::min(nc, 8); ++c) r.channelPeakDb[c] = gainToDb(chPeak[(size_t)c]);
    if (nc == 6 || nc == 8) {
        r.lfeHighRatio = highShare(a.ch[3], fs);
        Audio dm; dm.sampleRate = fs; dm.bitsPerSample = a.bitsPerSample;
        dm.ch.assign(2, std::vector<float>((size_t)n));
        const float k = 0.70710678f;   // -3 dB for centre and surrounds, LFE left out (ITU-R BS.775)
        for (int64_t i = 0; i < n; ++i) {
            float l = a.ch[0][(size_t)i] + k * a.ch[2][(size_t)i] + k * a.ch[4][(size_t)i];
            float rr = a.ch[1][(size_t)i] + k * a.ch[2][(size_t)i] + k * a.ch[5][(size_t)i];
            if (nc == 8) { l += k * a.ch[6][(size_t)i]; rr += k * a.ch[7][(size_t)i]; }   // 7.1: the rear surrounds too
            dm.ch[0][(size_t)i] = l;
            dm.ch[1][(size_t)i] = rr;
        }
        const Report d = analyze(dm);
        r.downmixTruePeakDbtp = d.truePeakDbtp;
        r.downmixLufs = d.integratedLufs;
        r.downmixCorrelation = d.correlation;
    }

    std::sort(r.events.begin(), r.events.end(), [](const Event& x, const Event& y) { return x.start < y.start; });
    r.music = analyzeMusic(a);   // music cut hints (judged only when the preset asks for them)
    return r;
}

DataStream findSmpte337(const Audio& a) {
    DataStream d;
    const int nc = a.channels();
    const int64_t n = std::min<int64_t>(a.length(), (int64_t)(a.sampleRate * 10.0));
    // the sync words, left-justified in 24 bit: 16-bit, 20-bit and 24-bit mode
    struct Mode { int bits; int32_t pa, pb; int shift; };
    auto s24 = [](int32_t v) { return v >= 0x800000 ? v - 0x1000000 : v; };
    const Mode modes[] = { { 16, s24(0xF87200), s24(0x4E1F00), 8 }, { 20, s24(0x6F8720), s24(0x54E1F0), 4 }, { 24, s24(0x96F872), s24(0xA54E1F), 0 } };
    for (int p = 0; p + 1 < nc; p += 2) {
        const float* A = a.ch[(size_t)p].data();
        const float* B = a.ch[(size_t)p + 1].data();
        for (const auto& m : modes) {
            int hits = 0, type = -1;
            for (int64_t i = 0; i + 1 < n; ++i) {
                const int32_t x = (int32_t)std::lround((double)A[i] * 8388608.0);
                if (std::abs(x - m.pa) > 2) continue;
                const int32_t y = (int32_t)std::lround((double)B[i] * 8388608.0);
                if (std::abs(y - m.pb) > 2) continue;
                const int32_t pc = (int32_t)std::lround((double)A[i + 1] * 8388608.0) & 0xFFFFFF;
                // the data type: FFmpeg's s337m demuxer reads Pc as a 16-bit value at the top of the word
                // (bits 8..12 of the 24-bit container); some writers put it at the bottom of the word. Both are accepted.
                const int top = (pc >> 8) & 0x1F, bottom = (pc >> m.shift) & 0x1F;
                type = top == 28 || bottom == 28 ? 28 : (top == 1 || bottom == 1 ? 1 : top);
                if (++hits >= 3) break;
            }
            if (hits >= 3) { d.pair = p / 2; d.bits = m.bits; d.type = type; return d; }
        }
    }
    return d;
}

std::vector<Smpte337Burst> extractSmpte337(const Audio& a, int pair, int bits) {
    std::vector<Smpte337Burst> out;
    if (pair < 0 || 2 * pair + 1 >= a.channels() || (bits != 16 && bits != 20 && bits != 24)) return out;
    const float* A = a.ch[(size_t)pair * 2].data();
    const float* B = a.ch[(size_t)pair * 2 + 1].data();
    const int64_t n = a.length();
    auto word = [](float v) { int32_t x = (int32_t)std::lround((double)v * 8388608.0); return x & 0xFFFFFF; };
    const int32_t pa = bits == 16 ? 0xF87200 : bits == 20 ? 0x6F8720 : 0x96F872;
    const int32_t pb = bits == 16 ? 0x4E1F00 : bits == 20 ? 0x54E1F0 : 0xA54E1F;
    const int32_t mask = bits == 16 ? 0xFFFF00 : bits == 20 ? 0xFFFFF0 : 0xFFFFFF;
    std::vector<int64_t> starts;
    for (int64_t i = 0; i + 2 < n; ++i)
        if ((word(A[i]) & mask) == pa && (word(B[i]) & mask) == pb) starts.push_back(i);
    const int wb = bits == 16 ? 2 : 3;
    for (size_t k = 0; k < starts.size(); ++k) {
        const int64_t s0 = starts[k] + 2;   // after Pa/Pb and Pc/Pd
        const int64_t s1 = k + 1 < starts.size() ? starts[k + 1] : n;
        if (s1 <= s0) continue;
        Smpte337Burst b;
        b.sample = starts[k];
        b.payload.reserve((size_t)(s1 - s0) * 2 * (size_t)wb);
        for (int64_t i = s0; i < s1; ++i)
            for (const float* C : { A, B }) {
                const int32_t w = word(C[i]) & mask;
                if (wb == 2) { b.payload.push_back((uint8_t)(w >> 16)); b.payload.push_back((uint8_t)(w >> 8)); }
                else { b.payload.push_back((uint8_t)(w >> 16)); b.payload.push_back((uint8_t)(w >> 8)); b.payload.push_back((uint8_t)w); }
            }
        out.push_back(std::move(b));
    }
    return out;
}

double highShare(const std::vector<float>& x, double fs) {
    // 4th-order Butterworth-like high-pass at 150 Hz (two RBJ biquads, Q 0.54 and 1.31): energy above / all energy
    auto hp = [fs](double q) {
        Biquad b;
        const double w = 2.0 * kPi * 150.0 / fs, cw = std::cos(w), al = std::sin(w) / (2.0 * q), a0 = 1.0 + al;
        b.b0 = (1.0 + cw) / 2.0 / a0; b.b1 = -(1.0 + cw) / a0; b.b2 = (1.0 + cw) / 2.0 / a0;
        b.a1 = -2.0 * cw / a0; b.a2 = (1.0 - al) / a0;
        return b;
    };
    Biquad h1 = hp(0.5412), h2 = hp(1.3066);
    double all = 0, high = 0;
    for (float v : x) {
        const double h = h2.run(h1.run(v));
        all += (double)v * v; high += h * h;
    }
    return all > 1e-12 ? std::min(1.0, high / all) : 0.0;
}

int detectSurroundOrder(const Audio& a) {
    if (a.channels() != 6) return 0;
    double share[6], peak[6];
    for (int c = 0; c < 6; ++c) {
        share[c] = highShare(a.ch[(size_t)c], a.sampleRate);
        float pk = 0; for (float v : a.ch[(size_t)c]) pk = std::max(pk, std::fabs(v));
        peak[c] = pk;
    }
    // an LFE candidate: has signal, and (almost) nothing above 150 Hz while the full-range channels have
    auto isLfe = [&](int c) { return peak[c] > 1e-4 && share[c] < 0.08; };
    auto fullRange = [&](int c) { return peak[c] > 1e-4 && share[c] > 0.15; };
    const bool lfe3 = isLfe(3), lfe5 = isLfe(5);
    if (lfe3 && !lfe5 && (fullRange(1) || fullRange(5))) return 1;
    if (lfe5 && !lfe3 && (fullRange(1) || fullRange(3))) return 2;
    // a LFE with some content above 150 Hz: still clearly darker than every other used channel
    auto darkest = [&](int c) {
        if (peak[c] <= 1e-4) return false;
        for (int o = 0; o < 6; ++o) if (o != c && peak[o] > 1e-4 && share[o] < share[c] * 2.0) return false;
        return true;
    };
    if (darkest(3)) return 1;
    if (darkest(5)) return 2;
    return 0;
}

void filmToSmpte(Audio& a) {
    if (a.channels() != 6) return;
    // film: 0 L, 1 C, 2 R, 3 Ls, 4 Rs, 5 LFE  ->  SMPTE: L R C LFE Ls Rs
    std::vector<std::vector<float>> c = std::move(a.ch);
    a.ch.clear();
    for (int idx : { 0, 2, 1, 5, 3, 4 }) a.ch.push_back(std::move(c[(size_t)idx]));
}

std::vector<Event> truePeakOvers(const Report& r, double limitDbtp) {
    std::vector<std::pair<double, double>> hits;
    for (size_t f = 0; f < r.truePeak10ms.size(); ++f)
        if (r.truePeak10ms[f] > limitDbtp + 1e-6) hits.push_back({ (double)f * 0.01, r.truePeak10ms[f] });
    std::vector<Event> out;
    group(out, Event::Kind::TruePeakOver, hits, 1.0, true);
    return out;
}

std::string formatTimecode(double seconds, double fps) {
    if (seconds < 0) seconds = 0;
    const int ifps = (int)std::lround(fps);
    const long long frames = (long long)std::floor(seconds * fps + 1e-6);
    const long long ff = frames % ifps, s = frames / ifps;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%02lld:%02lld:%02lld:%02lld", s / 3600, (s / 60) % 60, s % 60, ff);
    return buf;
}

std::string formatClock(double seconds) {
    if (seconds < 0) seconds = 0;
    const long long ms = (long long)std::llround(seconds * 1000.0);
    const long long h = ms / 3600000, m = (ms / 60000) % 60, s = (ms / 1000) % 60, f = ms % 1000;
    char buf[32];
    if (h > 0) std::snprintf(buf, sizeof buf, "%lld:%02lld:%02lld.%03lld", h, m, s, f);
    else std::snprintf(buf, sizeof buf, "%lld:%02lld.%03lld", m, s, f);
    return buf;
}

} // namespace mark
