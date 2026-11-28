// MARK core tests: EBU Tech 3341/3342 reference cases, true peak, stereo and error detection, REAPER CSV.
// Plain C++ (no JUCE): runs on every system in the build.
#include "../src/core/Analysis.h"
#include "../src/core/Markers.h"
#include "../src/core/Preset.h"
#include <cmath>
#include <cstdio>
#include <string>

using namespace mark;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}
static bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

static Audio sine(double fs, double seconds, double dbfs, double hz = 1000.0, int ch = 2, double phase = 0.0) {
    Audio a; a.sampleRate = fs; a.bitsPerSample = 24;
    const auto n = (size_t)std::llround(fs * seconds);
    const double amp = std::pow(10.0, dbfs / 20.0);
    a.ch.assign((size_t)ch, std::vector<float>(n));
    for (size_t i = 0; i < n; ++i) {
        const float v = (float)(amp * std::sin(2.0 * 3.14159265358979323846 * hz * (double)i / fs + phase));
        for (int c = 0; c < ch; ++c) a.ch[(size_t)c][i] = v;
    }
    return a;
}
static void append(Audio& a, const Audio& b) { for (size_t c = 0; c < a.ch.size(); ++c) a.ch[c].insert(a.ch[c].end(), b.ch[c].begin(), b.ch[c].end()); }

int main() {
    char buf[200];
    // EBU Tech 3341 case 1/2: stereo 1 kHz at -23 / -33 dBFS -> -23.0 / -33.0 LUFS (+-0.1)
    for (double fs : { 44100.0, 48000.0, 96000.0 }) {
        auto r = analyze(sine(fs, 20.0, -23.0));
        std::snprintf(buf, sizeof buf, "1 kHz -23 dBFS @ %.0f Hz -> %.2f LUFS", fs, r.integratedLufs);
        check(near(r.integratedLufs, -23.0, 0.1), buf);
    }
    {
        auto r = analyze(sine(48000, 20.0, -33.0));
        std::snprintf(buf, sizeof buf, "1 kHz -33 dBFS -> %.2f LUFS", r.integratedLufs);
        check(near(r.integratedLufs, -33.0, 0.1), buf);
    }
    // Tech 3341 case 3-style gating: -36 / -23 / -36 dBFS (10 s / 60 s / 10 s) -> -23.0
    {
        Audio a = sine(48000, 10, -36); append(a, sine(48000, 60, -23)); append(a, sine(48000, 10, -36));
        auto r = analyze(a);
        std::snprintf(buf, sizeof buf, "gated -36/-23/-36 -> %.2f LUFS", r.integratedLufs);
        check(near(r.integratedLufs, -23.0, 0.1), buf);
    }
    // Tech 3342 case 1: 20 s -20 dBFS + 20 s -30 dBFS -> LRA 10 LU (+-1)
    {
        Audio a = sine(48000, 20, -20); append(a, sine(48000, 20, -30));
        auto r = analyze(a);
        std::snprintf(buf, sizeof buf, "LRA -20/-30 -> %.2f LU", r.loudnessRangeLu);
        check(near(r.loudnessRangeLu, 10.0, 1.0), buf);
    }
    // true peak: fs/4 sine, 45 degrees: samples at 0.354, peak between them 0.5 (-6.02 dBTP)
    {
        Audio a = sine(48000, 2.0, -6.0206, 12000.0, 2, 3.14159265358979323846 / 4.0);
        for (auto& c : a.ch) for (size_t i = 0; i < 480; ++i) c[i] *= (float)i / 480.0f;   // 10 ms fade-in (no start click)
        auto r = analyze(a);
        std::snprintf(buf, sizeof buf, "true peak fs/4 -> %.2f dBTP (sample peak %.2f dBFS)", r.truePeakDbtp, r.samplePeakDbfs);
        check(near(r.truePeakDbtp, -6.02, 0.15) && r.samplePeakDbfs < -8.5, buf);
    }
    // stereo: identical channels, a silent channel, real stereo, inverted polarity
    {
        auto r = analyze(sine(48000, 3.0, -20.0));
        check(r.identicalChannels && r.silentChannel < 0, "mono as stereo found");
        Audio a = sine(48000, 3.0, -20.0); for (auto& v : a.ch[1]) v = 0.0f;
        r = analyze(a);
        check(r.silentChannel == 1, "silent right channel found");
        Audio b = sine(48000, 3.0, -20.0); Audio c = sine(48000, 3.0, -20.0, 1300.0); b.ch[1] = c.ch[1];
        r = analyze(b);
        check(!r.identicalChannels && r.silentChannel < 0, "real stereo is real stereo");
        Audio d = sine(48000, 3.0, -20.0); for (auto& v : d.ch[1]) v = -v;
        r = analyze(d);
        int ph = 0; for (auto& e : r.events) if (e.kind == Event::Kind::OutOfPhase) ++ph;
        std::snprintf(buf, sizeof buf, "inverted polarity: correlation %.2f, %d passage(s)", r.correlation, ph);
        check(r.correlation < -0.99 && ph == 1, buf);
    }
    // clipping and a dropout
    {
        Audio a = sine(48000, 6.0, -12.0);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 5; ++i) a.ch[(size_t)c][48000 * 2 + (size_t)i] = 1.0f;
        for (int c = 0; c < 2; ++c) for (size_t i = 48000 * 4; i < 48000 * 4 + 48000; ++i) a.ch[(size_t)c][i] = 0.0f;
        auto r = analyze(a);
        int clips = 0, gaps = 0; double gapAt = -1, clipAt = -1;
        for (auto& e : r.events) {
            if (e.kind == Event::Kind::Clipping) { ++clips; clipAt = e.start; }
            if (e.kind == Event::Kind::SilenceGap) { ++gaps; gapAt = e.start; }
        }
        std::snprintf(buf, sizeof buf, "clipping at %.3f s, dropout at %.2f s", clipAt, gapAt);
        check(clips == 1 && near(clipAt, 2.0, 0.001) && gaps == 1 && near(gapAt, 4.0, 0.02), buf);

        Preset p = Preset::builtIn()[0];
        auto checks = evaluate(r, p);
        check(verdictOf(checks) == Verdict::NeedsCorrection, std::string("verdict: ") + verdictText(verdictOf(checks)));
        int id = 1;
        auto ms = autoMarkers(r, p, id);
        std::string csv = reaperCsv(ms);
        std::printf("%s", csv.c_str());
        check(csv.rfind("#,Name,Start,End,Length\n", 0) == 0 && csv.find("Clipping") != std::string::npos
              && csv.find("0:00:02.000") != std::string::npos && csv.find("R1,Dropout 1.0 s,0:00:04.000,0:00:05.000,0:00:01.000") != std::string::npos,
              "REAPER CSV");
        ms[0].ignored = true;
        check(reaperCsv(ms).find("Clipping") == std::string::npos, "ignored markers are not exported");
    }
    // a clean file at the target passes
    {
        Audio b = sine(48000, 10.0, -23.0); Audio c = sine(48000, 10.0, -23.0, 1300.0); b.ch[1] = c.ch[1];
        auto r = analyze(b);
        auto checks = evaluate(r, Preset::builtIn()[0]);
        for (auto& k : checks) std::printf("      %-16s %-22s %d %s\n", k.label.c_str(), k.value.c_str(), (int)k.status, k.hint.c_str());
        check(verdictOf(checks) == Verdict::Approved, std::string("clean file: ") + verdictText(verdictOf(checks)));
    }
    check(formatTimecode(83.5, 25.0) == "00:01:23:12", "timecode 25 fps");
    check(csvSafe("a,b\"c") == "a;b'c", "csv-safe text");

    std::printf(failures ? "\n%d test(s) FAILED\n" : "\nall tests passed\n", failures);
    return failures ? 1 : 0;
}
