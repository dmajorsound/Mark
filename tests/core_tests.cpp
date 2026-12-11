// MARK core tests: EBU Tech 3341/3342 reference cases, true peak, stereo and error detection, REAPER CSV.
// Plain C++ (no JUCE): runs on every system in the build.
#include "../src/core/Rpp.h"
#include "../src/core/Analysis.h"
#include "../src/core/Grading.h"
#include "../src/core/Moodle.h"
#include "../src/core/Markers.h"
#include "../src/core/Preset.h"
#include "../src/core/Rename.h"
#include "../src/core/Fingerprint.h"
#include "../src/core/Sync.h"
#include "../src/core/Scene.h"
#include "../src/core/Assignment.h"
#include "../src/core/I18n.h"
#include <algorithm>
#include <random>
#include <cmath>
#include <cstdio>
#include <string>
#include <random>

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
        // the hint markers on: loudest moment, a hard start / end etc. come with the faults
        {
            int hid = 1;
            const auto hm = autoMarkers(r, p, hid);
            int hints = 0; bool loudest = false;
            for (auto& m : hm) if (m.status == Status::Info) { ++hints; loudest = loudest || m.text.rfind("Loudest moment", 0) == 0; }
            check(hints > 0 && loudest, "hint markers: the loudest moment is marked");
        }
        p.hintMarkers = false;   // below: the fault markers alone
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

    // ---- 5.1 ----
    {
        auto five = [](bool film, bool lfeHigh, bool centerEmpty) {
            Audio a; a.sampleRate = 48000; a.bitsPerSample = 24;
            const size_t n = 48000 * 6;
            a.ch.assign(6, std::vector<float>(n));
            const double tw = 2.0 * 3.14159265358979323846;
            for (size_t i = 0; i < n; ++i) {
                const double t = (double)i / 48000.0;
                const float L = (float)(0.1 * std::sin(tw * 440 * t) + 0.05 * std::sin(tw * 3100 * t));
                const float R = (float)(0.1 * std::sin(tw * 523 * t) + 0.05 * std::sin(tw * 2700 * t));
                const float C = centerEmpty ? 0.0f : (float)(0.12 * std::sin(tw * 300 * t) + 0.04 * std::sin(tw * 1800 * t));
                const float LFE = (float)(0.3 * std::sin(tw * 45 * t) + (lfeHigh ? 0.2 * std::sin(tw * 1000 * t) : 0.0));
                const float Ls = (float)(0.05 * std::sin(tw * 660 * t) + 0.03 * std::sin(tw * 4100 * t));
                const float Rs = (float)(0.05 * std::sin(tw * 700 * t) + 0.03 * std::sin(tw * 3900 * t));
                const float smpte[6] = { L, R, C, LFE, Ls, Rs }, filmO[6] = { L, C, R, Ls, Rs, LFE };
                for (int c = 0; c < 6; ++c) a.ch[(size_t)c][i] = film ? filmO[c] : smpte[c];
            }
            return a;
        };
        Preset p5; for (auto& p : Preset::builtIn()) if (p.channels == 6) p5 = p;
        check(p5.channels == 6, "5.1 preset");
        Audio s1 = five(false, false, false);
        check(detectSurroundOrder(s1) == 1, "5.1 SMPTE/ITU order found (LFE 4th)");
        Audio f1 = five(true, false, false);
        check(detectSurroundOrder(f1) == 2, "5.1 film order found (LFE 6th)");
        filmToSmpte(f1);
        check(detectSurroundOrder(f1) == 1 && f1.ch[2] == s1.ch[2] && f1.ch[3] == s1.ch[3], "film order put into SMPTE order");
        s1.detectedOrder = 1;
        auto r = analyze(s1);
        auto st = [&](const std::vector<Check>& cs, const char* id) { for (auto& c : cs) if (c.id == id) return (int)c.status; return -1; };
        auto cs = evaluate(r, p5);
        std::snprintf(buf, sizeof buf, "5.1 checks: layout %d, lfe %d (%.3f above 150 Hz), center %d, surrounds %d, downmix %d (%.1f dBTP, %.1f LUFS)",
                      st(cs, "layout"), st(cs, "lfe"), r.lfeHighRatio, st(cs, "center"), st(cs, "surrounds"), st(cs, "downmix"), r.downmixTruePeakDbtp, r.downmixLufs);
        check(st(cs, "layout") == 0 && st(cs, "lfe") == 0 && st(cs, "center") == 0 && st(cs, "surrounds") == 0 && st(cs, "downmix") >= 0 && st(cs, "stereo") == -1, buf);
        Audio fl = five(true, false, false); fl.detectedOrder = detectSurroundOrder(fl); filmToSmpte(fl);
        cs = evaluate(analyze(fl), p5);
        check(st(cs, "layout") == 1, "film order delivered, SMPTE expected: warn");
        Audio hi = five(false, true, true);
        check(detectSurroundOrder(hi) == 1, "order found with a LFE that has some highs");
        hi.detectedOrder = 1;
        cs = evaluate(analyze(hi), p5);
        check(st(cs, "lfe") == 1 && st(cs, "center") == 1, "LFE with 1 kHz and an empty center: warn");
        Audio sp = five(false, false, false); sp.layout = Audio::Layout::SplitMono; sp.splitFiles = 5; sp.splitMissing = { "Ls" };
        cs = evaluate(analyze(sp), p5);
        check(st(cs, "layout") == 2, "split mono set without Ls: fail");
    }

    // ---- Dolby E (SMPTE 337 preambles in a channel pair, 20-bit) ----
    {
        Audio a; a.sampleRate = 48000; a.bitsPerSample = 24;
        a.ch.assign(2, std::vector<float>(48000));
        std::mt19937 rng(1); std::uniform_int_distribution<int> u(-4000000, 4000000);
        for (size_t i = 0; i < 48000; ++i) { a.ch[0][i] = (float)u(rng) / 8388608.0f; a.ch[1][i] = (float)u(rng) / 8388608.0f; }
        auto put = [&](size_t i, int32_t v24, int ch) { if (v24 >= 0x800000) v24 -= 0x1000000; a.ch[(size_t)ch][i] = (float)((double)v24 / 8388608.0); };
        for (size_t f = 0; f < 48000 - 2000; f += 1920) { put(f, 0x6F8720, 0); put(f, 0x54E1F0, 1); put(f + 1, (28 << 4) | 0x000, 0); }
        auto ds = findSmpte337(a);
        check(ds.pair == 0 && ds.bits == 20 && ds.type == 28, "Dolby E found in ch 1/2 (20 bit, type 28)");
        auto r = analyze(a);
        auto cs = evaluate(r, Preset::builtIn()[0]);
        bool info = false; for (auto& c : cs) if (c.id == "data" && c.value.find("Dolby E") != std::string::npos) info = true;
        int id = 1;
        check(info && cs.size() <= 5 && autoMarkers(r, Preset::builtIn()[0], id).empty(), "a Dolby E file: reported, no loudness checks or markers on data");
        Audio plain = sine(48000, 2.0, -20.0);
        check(findSmpte337(plain).pair < 0, "no Dolby E in plain audio");
    }

    // ---- grading ----
    {
        Grading g = Grading::standard();
        check(g.mode == Grading::Mode::Points && g.pointsMax == 5.0 && g.passPoints == 3.0, "standard: points, 5 max, passed from 3");
        g.mode = Grading::Mode::Grade;
        GradeScale sc = GradeScale::austrian();
        std::vector<Check> checks = { { "lufs", "Integrated", "-20 LUFS", "", Status::Warn }, { "clip", "Clipping", "3", "", Status::Fail } };
        ReviewInput in; in.points = { -1, 24, 21 };
        Result r = computeResult(g, sc, checks, Verdict::ApprovedWithNotes, in);
        std::snprintf(buf, sizeof buf, "suggested technical %.0f, total %.0f / %.0f = %.0f %%, grade %d (%s)", r.suggested[0], r.total, r.totalMax, r.percent, r.grade, r.gradeLabelDe.c_str());
        check(near(r.suggested[0], 33, 1e-9) && near(r.percent, 78, 1e-9) && r.grade == 2 && r.passed, buf);
        in.lateDays = 2;
        r = computeResult(g, sc, checks, Verdict::ApprovedWithNotes, in);
        check(near(r.percent, 68, 1e-9) && r.grade == 3, "2 days late: -10 % -> grade 3");
        r = computeResult(g, sc, checks, Verdict::NeedsCorrection, in);
        check(!r.passed && r.grade == 5, "needs correction: not passed");
        g.mode = Grading::Mode::Points; g.pointsMax = 10; g.pointsRounding = 0.5;
        in.lateDays = 0;
        r = computeResult(g, sc, checks, Verdict::Approved, in);
        check(near(r.exercisePoints, 8.0, 1e-9) && near(r.percent, 80.0, 1e-9), "points mode: 78 % of 10 -> 8.0 (rounded to 0.5), shown as 80 %");
        // the test run's bug: 98 % of the criteria rounds to 5 of 5, which must read 100 %, not 98 %
        g.pointsMax = 5; g.passPoints = 3;
        ReviewInput full; full.points = { 39, 30, 29 };
        r = computeResult(g, sc, {}, Verdict::Approved, full);
        check(near(r.exercisePoints, 5.0, 1e-9) && near(r.percent, 100.0, 1e-9) && r.passed, "5 of 5 points is 100 %");
        full.exercisePoints = 4;   // Bernd's own total
        r = computeResult(g, sc, {}, Verdict::Approved, full);
        check(r.pointsGiven && near(r.exercisePoints, 4.0, 1e-9) && near(r.suggestedExercisePoints, 5.0, 1e-9) && near(r.percent, 80.0, 1e-9) && r.passed, "given 4 of 5: 80 %, passed");
        full.exercisePoints = 2.5;
        r = computeResult(g, sc, {}, Verdict::Approved, full);
        check(!r.passed, "2.5 of 5 (not more than half): not passed");
        g.pointsMax = 10;
        g.mode = Grading::Mode::Grade; g.passPercent = 80;
        r = computeResult(g, sc, checks, Verdict::Approved, in);
        check(!r.passed && r.grade == 5, "pass limit 80 %: 78 % is not passed");
        check(formatNumber(7.25, 1) == "7.3" || formatNumber(7.25, 1) == "7.2", "number format");
        check(formatNumber(10.0) == "10" && formatNumber(8.5) == "8.5", "number format without zeros");
    }
    // ---- REAPER project ----
    {
        const std::string rpp =
            "<REAPER_PROJECT 0.1 \"7.27/macOS-arm64\" 1733650000\n"
            "  RENDER_RANGE 0 12 95 18 1000\n"
            "  SELECTION 0 0\n"
            "  PROJOFFS 3600 0 0\n"
            "  MARKER 1 12 START 0 0 1\n"
            "  MARKER 2 20 \"Scene 2\" 1 0 1\n"
            "  MARKER 2 30 \"\" 1\n"
            "  <TRACK {A}\n"
            "    NAME DX\n"
            "    ISBUS 1 1\n"
            "    <ITEM\n      POSITION 12.5\n      LENGTH 3.25\n      MUTE 0 0\n      NAME \"Line 01\"\n"
            "      <SOURCE WAVE\n        FILE \"/media/dx_01.wav\"\n      >\n    >\n"
            "  >\n"
            "  <TRACK {B}\n"
            "    NAME \"Atmo Wald\"\n"
            "    ISBUS 2 -1\n"
            "    <ITEM\n      POSITION 10\n      LENGTH 40\n      MUTE 1 0\n"
            "      <SOURCE WAVE\n        FILE 'C:\\snd\\forest amb.wav'\n      >\n    >\n"
            "  >\n"
            "  <TRACK {C}\n    NAME FX\n  >\n"
            ">\n";
        RppProject pr; std::string err;
        const bool ok = parseRpp(rpp, pr, err);
        check(ok && pr.tracks.size() == 3 && pr.itemCount() == 2, "REAPER project: 3 tracks, 2 items");
        check(ok && pr.tracks[0].name == "DX" && pr.tracks[1].name == "Atmo Wald" && pr.tracks[1].depth == 1 && pr.tracks[2].depth == 0, "track names and folder depth");
        check(ok && pr.tracks[0].items[0].name == "Line 01" && near(pr.tracks[0].items[0].position, 12.5, 1e-9) && near(pr.tracks[0].items[0].length, 3.25, 1e-9), "item name, position and length");
        check(ok && pr.tracks[1].items[0].name == "forest amb.wav" && pr.tracks[1].items[0].muted, "item without a name: its file; muted");
        check(ok && near(pr.renderStart, 12.0, 1e-9) && near(pr.projectTcOffset, 3600.0, 1e-9) && near(pr.end(), 50.0, 1e-9), "render range start 12 s, project TC offset 1 h");
        check(ok && pr.markers.size() == 2 && pr.markers[1].name == "Scene 2" && near(pr.markers[1].end, 30.0, 1e-9), "marker and region");
        RppProject bad;
        check(!parseRpp("hello", bad, err), "not a REAPER project");
        // everything the arrangement draws: colours, gain, fades, FX, envelopes, takes, regions per file
        const std::string rpp2 =
            "<REAPER_PROJECT 0.1 \"7.27\" 1\n"
            "  RENDER_RANGE 3 0 0 18 1000\n"
            "  MARKER 1 10 \"Scene A\" 1 0 1\n  MARKER 1 20 \"\" 1\n"
            "  MARKER 2 30 \"Scene B\" 1 0 1\n  MARKER 2 45 \"\" 1\n"
            "  <TRACK\n    NAME DX\n    PEAKCOL 16777471\n    VOLPAN 0.5 -0.25 -1 -1 1\n    MUTESOLO 1 0 0\n"
            "    <FXCHAIN\n      BYPASS 0 0 0\n      <VST \"VST: ReaEQ (Cockos)\" reaeq.vst 0\n      >\n      BYPASS 1 0 0\n      <JS utility/volume \"\"\n      >\n    >\n"
            "    <VOLENV2\n      ACT 1 -1\n      VIS 1 1 1\n      PT 0 1 0\n      PT 12 0.5 1\n    >\n"
            "    <ITEM\n      POSITION 11\n      LENGTH 4\n      FADEIN 1 0.5 0 1 0 0 0\n      FADEOUT 2 0.25 1.5 1 0 0 0\n      COLOR 33488896 B\n"
            "      VOLPAN 2 0 -1 -1\n      NAME first\n      SOFFS 1.5\n"
            "      <SOURCE WAVE\n        FILE \"a.wav\"\n      >\n"
            "      <TAKEFX\n        <VST \"VST3: Pro-Q 3 (FabFilter)\" x\n        >\n      >\n"
            "      TAKE SEL\n      NAME second\n      VOLPAN 0.5 0 1 -1\n      PLAYRATE 2 1 0 -1 0 0.0025\n"
            "      <SOURCE WAVE\n        FILE \"/x/b.wav\"\n      >\n"
            "      <VOLENV\n        ACT 1 -1\n        PT 0 1 0\n        PT 2 0.25 0\n      >\n"
            "    >\n  >\n>\n";
        RppProject p2;
        const bool ok2 = parseRpp(rpp2, p2, err);
        const auto& tr = p2.tracks[0];
        check(ok2 && tr.muted && near(tr.volume, 0.5, 1e-9) && near(tr.pan, -0.25, 1e-9) && rppColourToRgb(tr.colour) == 0xff0000, "track: mute, volume, pan, colour");
        check(ok2 && tr.fx.size() == 2 && tr.fx[0] == "ReaEQ (Cockos)" && !tr.fxBypassed[0] && tr.fxBypassed[1], "track FX names and bypass");
        check(ok2 && tr.volEnv.active && tr.volEnv.points.size() == 2 && tr.volEnv.points[1].shape == 1, "track volume envelope");
        const auto& it2 = tr.items[0];
        check(ok2 && it2.name == "second" && it2.sourceFile == "/x/b.wav" && near(it2.playRate, 2.0, 1e-9), "the selected take");
        check(ok2 && near(it2.gain, 1.0, 1e-9), "gain: item volume x take volume");
        check(ok2 && near(it2.fadeIn.length, 0.5, 1e-9) && it2.fadeIn.shape == 1 && near(it2.fadeOut.length, 1.5, 1e-9), "fades; the crossfade length wins");
        check(ok2 && it2.takeFx.empty() && it2.volEnv.points.size() == 2, "take FX and envelope of the selected take");
        check(ok2 && rppColourToRgb(it2.colour) == 0x0000ff && rppColourToRgb(16576) == -1, "item colour; no colour");
        check(ok2 && p2.rendersRegions && p2.regionForFile("Ex3_Scene B.wav") == 1 && p2.regionForFile("Ex3_Scene_A.wav") == 0 && p2.regionForFile("x.wav") == -1, "the region of each rendered file");
        check(near(rppFadeGain(RppFade{ 1.0, 0, 0.0 }, 0.5), 0.5, 1e-9) && rppFadeGain(RppFade{ 1.0, 1, 0.0 }, 0.5) > 0.6, "fade shapes");
        // a track with only a pre-FX volume envelope (VOLENV) and one with VOLENV before VOLENV2
        const std::string rpp3 =
            "<REAPER_PROJECT 0.1 \"7.27\" 1\n"
            "  <TRACK\n    NAME A\n    <VOLENV\n      ACT 1 -1\n      VIS 1 1 1\n      PT 0 1 0\n      PT 5 0.5 0\n    >\n  >\n"
            "  <TRACK\n    NAME B\n    <VOLENV\n      PT 0 1 0\n    >\n    <VOLENV2\n      VIS 0 1 1\n      PT 0 0.7 0\n      PT 1 0.8 0\n      PT 2 0.9 0\n    >\n  >\n>\n";
        RppProject p3;
        const bool ok3 = parseRpp(rpp3, p3, err);
        check(ok3 && p3.tracks.size() == 2 && p3.tracks[0].volEnv.points.size() == 2 && p3.tracks[0].volEnv.visible, "pre-FX volume envelope when there is no other");
        check(ok3 && p3.tracks[1].volEnv.points.size() == 3 && !p3.tracks[1].volEnv.visible, "VOLENV2 replaces a pre-FX envelope read before it");
        // the take's channel mode: the active take's, 0 when not set
        const std::string rpp4 =
            "<REAPER_PROJECT 0.1 \"7.27\" 1\n  <TRACK\n"
            "    <ITEM\n      POSITION 0\n      LENGTH 1\n      NAME a\n      CHANMODE 3\n      <SOURCE WAVE\n        FILE \"a.wav\"\n      >\n    >\n"
            "    <ITEM\n      POSITION 2\n      LENGTH 1\n      NAME b\n      CHANMODE 2\n      <SOURCE WAVE\n        FILE \"b.wav\"\n      >\n"
            "      TAKE SEL\n      NAME c\n      <SOURCE WAVE\n        FILE \"c.wav\"\n      >\n    >\n  >\n>\n";
        RppProject p4;
        const bool ok4 = parseRpp(rpp4, p4, err);
        check(ok4 && p4.tracks.size() == 1 && p4.tracks[0].items.size() == 2 && p4.tracks[0].items[0].chanMode == 3 && p4.tracks[0].items[1].chanMode == 0, "take channel mode (mono left; the selected take has none)");
        // REAPER's track heights and what its arrange view hides: a hidden track, the children of a collapsed folder
        const std::string rpp5 =
            "<REAPER_PROJECT 0.1 \"7.27\" 1\n"
            "  <TRACK\n    NAME F\n    TRACKHEIGHT 120 0 0 0 0 0 0\n    ISBUS 1 1\n    BUSCOMP 0 2 0 0 0\n  >\n"
            "  <TRACK\n    NAME C\n    ISBUS 2 -1\n  >\n"
            "  <TRACK\n    NAME H\n    SHOWINMIX 1 0.6667 0.5 0 0.5 0 0 0\n  >\n"
            "  <TRACK\n    NAME V\n  >\n>\n";
        RppProject p5;
        const bool ok5 = parseRpp(rpp5, p5, err);
        check(ok5 && p5.tracks.size() == 4 && p5.tracks[0].height == 120 && !p5.tracks[0].hidden && p5.tracks[1].hidden && p5.tracks[2].hidden && !p5.tracks[3].hidden && p5.tracks[3].height == 0, "track heights; hidden tracks and collapsed folders");
    }
    // ---- the project against its render ----
    {
        const std::string rpp6 =
            "<REAPER_PROJECT 0.1 \"7.27\" 1\n"
            "  <TRACK\n    NAME A\n    <ITEM\n      POSITION 1\n      LENGTH 2\n      NAME a1\n    >\n    <ITEM\n      POSITION 40\n      LENGTH 2\n      NAME a2\n    >\n  >\n"
            "  <TRACK\n    NAME B\n    MUTESOLO 1 0 0\n    <ITEM\n      POSITION 5\n      LENGTH 2\n      NAME b1\n    >\n  >\n"
            "  <TRACK\n    NAME C\n    <ITEM\n      POSITION 6\n      LENGTH 1\n      MUTE 1 0\n      NAME c1\n    >\n  >\n>\n";
        RppProject p6; std::string err6;
        const bool ok6 = parseRpp(rpp6, p6, err6);
        const auto notes = rppRenderNotes(p6, 2.0, 30.0);   // the render: project 2 s to 32 s
        int after = 0, before = 0, muted = 0, solo = 0;
        for (auto& x : notes) { after += x.kind == "after"; before += x.kind == "before"; muted += x.kind == "muted"; solo += x.kind == "solo"; }
        check(ok6 && after == 1 && muted == 2 && solo == 0 && before == 0, "render notes: an item after the end, muted track and muted item");
        p6.tracks[0].soloed = true;
        int solo2 = 0, after2 = 0; for (auto& x : rppRenderNotes(p6, 2.0, 30.0)) { solo2 += x.kind == "solo"; after2 += x.kind == "after"; }
        check(solo2 == 1 && after2 == 1, "render notes: a soloed track");
        const auto n3 = rppRenderNotes(p6, 4.0, 30.0);   // starts at 4 s: a1 (1-3 s) is before it
        int before3 = 0; for (auto& x : n3) before3 += x.kind == "before";
        check(before3 == 1, "render notes: an item before the start");
    }
    // ---- duplicates: the same audio quieter, trimmed and with noise is found; other audio is not ----
    {
        std::mt19937 rng(7);
        std::normal_distribution<float> nd(0.0f, 1.0f);
        Audio a; a.sampleRate = 48000; a.ch.assign(2, std::vector<float>(48000 * 20));
        // a "mix": noise bursts with changing colour, like sounds
        float lp = 0;
        for (size_t i = 0; i < a.ch[0].size(); ++i) {
            const double t = (double)i / 48000.0;
            const float env = (float)(0.3 + 0.3 * std::sin(t * 2.1) * std::sin(t * 0.7));
            const float k = (float)(0.05 + 0.9 * (0.5 + 0.5 * std::sin(t * 1.3)));
            lp += k * (nd(rng) - lp);
            a.ch[0][i] = env * lp + 0.1f * (float)std::sin(2 * 3.14159 * (440 + 200 * std::sin(t)) * t);
            a.ch[1][i] = a.ch[0][i];
        }
        Audio b = a;   // -6 dB, 2.3 s cut off at the start, a little noise
        for (auto& c : b.ch) { c.erase(c.begin(), c.begin() + (long)(48000 * 2.3)); for (auto& v : c) v = 0.5f * v + 0.003f * nd(rng); }
        Audio d = a;   // other audio of the same kind
        lp = 0;
        for (size_t i = 0; i < d.ch[0].size(); ++i) {
            const double t = (double)i / 48000.0;
            const float k = (float)(0.05 + 0.9 * (0.5 + 0.5 * std::sin(t * 0.9 + 1)));
            lp += k * (nd(rng) - lp);
            d.ch[0][i] = d.ch[1][i] = (float)(0.3 + 0.3 * std::sin(t * 1.7)) * lp;
        }
        const auto fa = audioFingerprint(a), fb = audioFingerprint(b), fd = audioFingerprint(d);
        const auto mab = compareFingerprints(fa, fb), mad = compareFingerprints(fa, fd);
        std::printf("      fingerprint: same %.3f at %.2f s, other %.3f\n", mab.similarity, mab.offsetSec, mad.similarity);
        check(mab.similarity >= kDuplicateSimilarity && std::abs(mab.offsetSec - 2.3) < 0.1, "duplicate: quieter, trimmed, noisy copy found with its offset");
        check(mad.similarity < kDuplicateSimilarity, "duplicate: other audio is not a duplicate");
        Audio q = a; for (auto& c : q.ch) std::fill(c.begin(), c.end(), 0.0f);
        check(compareFingerprints(audioFingerprint(q), audioFingerprint(q)).similarity == 0.0, "duplicate: two silent files are not compared");
    }
    // ---- Moodle ----
    {
        auto m = parseMoodlePath({ "submissions", "Lena Huber_106181_assignsubmission_file_", "Huber_Lena_Ex3.wav" });
        check(m.ok && m.fullName == "Lena Huber" && m.id == "106181" && m.prefix == "Lena Huber_106181_assignsubmission_file_", "Moodle folder name");
        m = parseMoodlePath({ "Anna Maria Müller-Lang_99_assignsubmission_file_mix_final.wav" });
        check(m.ok && m.fullName == "Anna Maria Müller-Lang" && m.id == "99" && m.prefix == "Anna Maria Müller-Lang_99_assignsubmission_file_", "Moodle file-name prefix");
        std::string fi, la; splitName(m.fullName, fi, la);
        check(fi == "Anna Maria" && la == "Müller-Lang", "first / last name");
        check(!parseMoodlePath({ "Huber_Lena_Ex3.wav" }).ok, "no Moodle name in a plain file name");

        const std::string csv = "\xEF\xBB\xBF\"Identifier\",\"Full name\",\"Email address\",\"Status\",\"Grade\",\"Maximum Grade\",\"Grade can be changed\",\"Last modified (submission)\",\"Last modified (grade)\",\"Feedback comments\"\n"
                                "\"Participant 106181\",\"Lena Huber\",\"l.huber@example.org\",\"Submitted for grading\",\"\",\"100.00\",\"Yes\",\"Monday, 23 November 2026, 10:12 PM\",\"-\",\"\"\n"
                                "\"Participant 106182\",\"Jonas Bauer\",\"j.bauer@example.org\",\"No submission\",\"\",\"100.00\",\"Yes\",\"-\",\"-\",\"\"\n";
        Worksheet w;
        check(w.load(csv) && w.colGrade == 4 && w.colFeedback == 9 && w.bom, "grading worksheet columns");
        const int row = w.rowFor("106181");
        w.set(row, w.colGrade, "78.00");
        w.set(row, w.colFeedback, "QC: Approved, \"good\" mix");
        Worksheet w2; w2.load(w.text());
        check(row == 1 && w2.field(1, w2.colGrade) == "78.00" && w2.field(1, w2.colFeedback) == "QC: Approved, \"good\" mix" && w2.field(2, 1) == "Jonas Bauer" && near(w2.maxGrade(), 100, 1e-9),
              "worksheet written back: grade and comment changed, the rest the same");
    }
    check(csvSafe("a,b\"c") == "a;b'c", "csv-safe text");

    // ---- hint markers: silence at the start, a jump into a loud passage, silence at the end ----
    {
        const double fs = 48000;
        Audio a; a.sampleRate = fs; a.ch.assign(2, std::vector<float>());
        auto add = [&](double sec, double dbfs) {
            const Audio t = sine(fs, sec, dbfs);
            for (int c = 0; c < 2; ++c) a.ch[(size_t)c].insert(a.ch[(size_t)c].end(), t.ch[(size_t)c].begin(), t.ch[(size_t)c].end());
        };
        add(2.0, -200);   // silence (a tone at -200 dBFS is zero)
        add(10.0, -23.7); // about -23 LUFS
        add(6.0, -10.0);  // 13 LU louder
        add(1.0, -200);
        Report r = analyze(a);
        Preset p = Preset::builtIn()[0];
        p.loudnessHints = true;   // the loudness markers are an option (mixing exercises)
        int id = 1;
        auto ms = autoMarkers(r, p, id);
        bool head = false, tail = false, jump = false, loud = false;
        for (auto& m : ms) {
            if (m.text.rfind("Silence at the start: 2.0", 0) == 0) head = true;
            if (m.text.rfind("Silence at the end: 1.0", 0) == 0) tail = true;
            if (m.text.rfind("Loudness jump +1", 0) == 0 && m.time > 10.5 && m.time < 13.0) jump = true;
            if (m.text.rfind("Loud passage", 0) == 0 && m.time > 11.0 && m.time < 14.0) loud = true;
        }
        std::printf("   head %.2f s, tail %.2f s\n", r.headSilenceSec, r.tailSilenceSec);
        check(head && tail, "hint markers: silence at the start and at the end");
        check(jump && loud, "hint markers: the jump into the loud passage, and the passage");
    }

    // ---- batch renaming ----
    {
        using T = RenameRule::Type;
        auto rule = [](T t, int n = 0, std::string a = "", std::string b = "") { RenameRule r; r.type = t; r.count = n; r.text = a; r.with = b; return r; };
        RenameInput a { "Lena Huber_106181_assignsubmission_file_Mix_final_v3", ".wav", "Huber", "Lena", "106181", "2026-12-07", "Abgabe 3" };
        check(applyRules({ rule(T::RemoveMoodle) }, a, 0) == "Mix_final_v3", "rename: Moodle's name and ID removed");
        check(applyRules({ rule(T::RemoveMoodle), rule(T::TrimEnd, 9) }, a, 0) == "Mix", "rename: cut at the end");
        RenameInput u { "\xc3\x9c" "bung_M\xc3\xbc" "ller", ".wav" };
        check(applyRules({ rule(T::TrimStart, 6) }, u, 0) == "M\xc3\xbc" "ller", "rename: umlauts count as one character");
        check(applyRules({ rule(T::Replace, 0, "_FINAL", "") }, { "Mix_final_FINAL", ".wav" }, 0) == "Mix", "rename: replace ignores case");
        RenameRule w = rule(T::Replace, 0, "v*", "");
        w.wildcards = true;
        check(applyRules({ w }, { "Mixv12", ".wav" }, 0) == "Mix", "rename: wildcard");
        RenameRule n = rule(T::Number, 1); n.text = "_"; n.digits = 2;
        check(applyRules({ n }, { "Mix", ".wav" }, 4) == "05_Mix", "rename: numbering from 1 in list order");
        check(applyRules({ rule(T::RemoveMoodle), rule(T::Schema, 0, "{last}_{first}_{name}") }, a, 0) == "Huber_Lena_Mix_final_v3", "rename: schema from building blocks");
        check(applyRules({ rule(T::Schema, 0, "{last}_{first}_{name}") }, { "Mix", ".wav" }, 0) == "Mix", "rename: empty blocks leave no doubled separators");
        check(applyRules({ rule(T::Suffix, 0, ": final?") }, { "Mix", ".wav" }, 0) == "Mix_ final_", "rename: characters a file name cannot have");
        auto plan = planRenames({ rule(T::TrimEnd, 3) }, { { "MixA_v1", ".wav" }, { "MixA_v2", ".wav" }, { "Ab", ".wav" } }, { "mixa.aif" });
        check(plan[0].to == "MixA.wav" && plan[1].to == "MixA_2.wav" && plan[1].collision && plan[2].to == "Ab.wav" && plan[2].empty,
              "rename: same names get a counter, an empty result keeps the old name");
    }

    // ---- music cut: beat jumps and the loop seam ----
    {
        // a drum loop at 120 BPM: kick on every beat, hat on the off-beats, a little noise; bars of 4 beats
        auto drums = [](double fs, double beatsN, double bpm, uint32_t seed) {
            Audio a; a.sampleRate = fs; a.bitsPerSample = 24;
            const size_t n = (size_t)std::llround(beatsN * 60.0 / bpm * fs);
            a.ch.assign(2, std::vector<float>(n, 0.0f));
            uint32_t rnd = seed;
            auto noise = [&rnd] { rnd = rnd * 1664525u + 1013904223u; return (float)((rnd >> 8) / 8388608.0 - 1.0); };
            const double per = 60.0 / bpm;
            for (size_t i = 0; i < n; ++i) {
                const double t = (double)i / fs;
                const double pb = std::fmod(t, per), ph = std::fmod(t + per / 2, per);
                const int beatNo = (int)(t / per);
                float x = 0.002f * noise();
                x += (float)((beatNo % 4 == 0 ? 0.7 : 0.5) * std::exp(-pb * 25.0) * std::sin(2 * 3.14159265 * 55.0 * pb));
                x += (float)(0.25 * std::exp(-pb * 60.0) * noise());
                x += (float)(0.12 * std::exp(-ph * 90.0) * noise());
                a.ch[0][i] = x; a.ch[1][i] = 0.95f * x;
            }
            return a;
        };
        const double fs = 48000.0;
        // 32 beats, a clean loop
        Audio loop = drums(fs, 32, 120.0, 7);
        MusicResult m = analyzeMusic(loop);
        std::printf("music: %.1f BPM conf %.2f rhythmic %d, loop shift %.0f ms, seam step %.1f dB, %zu hits\n", m.bpm, m.confidence, (int)m.rhythmic, m.loopShiftMs, m.seamStepDb, m.hits.size());
        check(m.rhythmic && near(m.bpm, 120.0, 2.0), "music: 120 BPM drums found as rhythmic");
        check(near(m.loopShiftMs, 0.0, 25.0), "music: a loop of whole beats runs on over the seam");
        bool loopHint = false; for (auto& h : m.hits) loopHint |= h.kind != MusicHit::Kind::BeatJump;
        check(!loopHint, "music: a clean loop gets no loop hint");
        // the same loop 110 ms too long: the beat after the seam comes late
        Audio longer = drums(fs, 32.22, 120.0, 7);
        MusicResult ml = analyzeMusic(longer);
        bool lb = false; for (auto& h : ml.hits) if (h.kind == MusicHit::Kind::LoopBeat) lb = true;
        std::printf("music: loop 110 ms too long -> shift %.0f ms\n", ml.loopShiftMs);
        check(lb && near(ml.loopShiftMs, 110.0, 30.0), "music: a loop 110 ms too long gets a loop beat hint");
        // a cut off the grid: 130 ms taken out in the middle (beat 16 comes early)
        Audio cut = drums(fs, 32, 120.0, 9);
        const size_t at = (size_t)(16.0 * 0.5 * fs) - (size_t)(0.2 * fs), gone = (size_t)(0.13 * fs);
        for (auto& c : cut.ch) c.erase(c.begin() + (long)at, c.begin() + (long)(at + gone));
        MusicResult mc = analyzeMusic(cut);
        bool jump = false; double jt = 0, jv = 0;
        for (auto& h : mc.hits) if (h.kind == MusicHit::Kind::BeatJump) { jump = true; jt = h.time; jv = h.value; }
        std::printf("music: cut of 130 ms at %.2f s -> jump at %.2f s, %.0f ms\n", (double)at / fs, jt, jv);
        check(jump && near(jt, (double)at / fs, 0.6) && near(std::fabs(jv), 130.0, 35.0), "music: a beat cut 130 ms off the grid is found");
        bool cleanJump = false; for (auto& h : m.hits) if (h.kind == MusicHit::Kind::BeatJump) cleanJump = true;
        check(!cleanJump, "music: no beat jump in uncut drums");
        // one whole beat taken out: still on the beat, but the bar is a beat short (the downbeat moves)
        {
            Audio bar = drums(fs, 48, 120.0, 11);
            const size_t b0 = (size_t)(24.0 * 0.5 * fs) - (size_t)(0.1 * fs);
            for (auto& c : bar.ch) c.erase(c.begin() + (long)b0, c.begin() + (long)(b0 + (size_t)(0.5 * fs)));
            const MusicResult mb = analyzeMusic(bar);
            int offBeat = 0, barJump = 0; double bt = 0, bv = 0;
            for (auto& h : mb.hits) { if (h.kind == MusicHit::Kind::BeatJump) ++offBeat; if (h.kind == MusicHit::Kind::BarJump) { ++barJump; bt = h.time; bv = h.value; } }
            std::printf("music: one beat removed at %.2f s -> %d bar hint(s) at %.2f s (%+.0f beats), %d off-beat hints, bar of %d\n", (double)b0 / fs, barJump, bt, bv, offBeat, mb.beatsPerBar);
            check(mb.beatsPerBar == 4 && barJump == 1 && offBeat == 0 && near(bt, (double)b0 / fs, 1.5) && near(std::fabs(bv), 1.0, 0.1), "music: a cut on the beat that shortens the bar by one beat is found");
            // half a beat taken out: the cut lands on the off-beat
            Audio half = drums(fs, 48, 120.0, 12);
            for (auto& c : half.ch) c.erase(c.begin() + (long)b0, c.begin() + (long)(b0 + (size_t)(0.25 * fs)));
            const MusicResult mh = analyzeMusic(half);
            double hs = 0, ht = 0; for (auto& h : mh.hits) if (h.kind == MusicHit::Kind::BeatJump) { hs = h.share; ht = h.time; }
            std::printf("music: half a beat removed -> %.0f %% of a beat at %.2f s\n", hs * 100.0, ht);
            check(near(std::fabs(hs), 0.5, 0.06) && near(ht, (double)b0 / fs, 0.4), "music: a cut on the off-beat (half a beat) is found, with its share of the beat");
            // the place of the 130 ms cut and its accuracy
            double ct = 0, cs = 0, acc = 0; for (auto& h : mc.hits) if (h.kind == MusicHit::Kind::BeatJump) { ct = h.time; cs = h.share; acc = h.accuracyMs; }
            check(near(ct, (double)at / fs, 0.3) && near(std::fabs(cs), 0.26, 0.03) && acc > 5 && acc < 20, "music: the cut's place within 0.3 s, 26 % of a beat, accuracy about 12 ms");
            // a loop of 30 beats: on the beat, not whole bars
            const MusicResult m30 = analyzeMusic(drums(fs, 30, 120.0, 13));
            bool bars = false; for (auto& h : m30.hits) if (h.kind == MusicHit::Kind::LoopBars) bars = near(h.value, 30.0, 0.1);
            check(bars, "music: a loop of 30 beats is not whole bars");
        }
        // a click at the seam (the loop ends on a hard step)
        Audio click = loop;
        for (auto& c : click.ch) { c[c.size() - 1] = 0.6f; c[c.size() - 2] = 0.6f; }
        MusicResult mk = analyzeMusic(click);
        bool ck = false; for (auto& h : mk.hits) if (h.kind == MusicHit::Kind::LoopClick) ck = true;
        check(ck, "music: a click at the seam is found");
        // other tempi: 93 BPM clean, 140 BPM with a cut of 90 ms
        MusicResult m93 = analyzeMusic(drums(fs, 40, 93.0, 3));
        check(m93.rhythmic && near(m93.bpm, 93.0, 2.0) && m93.hits.empty(), "music: 93 BPM clean drums, no hints");
        Audio c140 = drums(fs, 48, 140.0, 5);
        const size_t at2 = (size_t)(20.3 * 60.0 / 140.0 * fs), gone2 = (size_t)(0.09 * fs);
        for (auto& c : c140.ch) c.erase(c.begin() + (long)at2, c.begin() + (long)(at2 + gone2));
        MusicResult m140 = analyzeMusic(c140);
        int jumps140 = 0; for (auto& h : m140.hits) if (h.kind == MusicHit::Kind::BeatJump && near(h.time, (double)at2 / fs, 0.8)) ++jumps140;
        check(near(m140.bpm, 140.0, 2.5) && jumps140 == 1, "music: 140 BPM, a cut of 90 ms is found once");
        // noise and a sine: no beat, no hints
        Audio flat = sine(fs, 20.0, -20.0, 440.0);
        MusicResult mf = analyzeMusic(flat);
        check(!mf.rhythmic && mf.hits.empty(), "music: a steady tone has no beat and no hints");
        // the FFT
        std::vector<float> re(8, 0.0f), im(8, 0.0f); re[1] = 1.0f;
        fftRadix2(re, im);
        check(near(re[0], 1.0, 1e-5) && near(re[2], std::cos(-2 * 3.14159265 * 2 / 8), 1e-5), "music: FFT of a unit impulse at 1");
    }
    // ---- speech sense: sentences from Whisper's segments ----
    {
        std::vector<TimedText> segs = {
            { 1.0, 4.0, " Ich habe am 3. Mai Dr. Huber gesehen. Er war", "de", 0.9 },
            { 4.0, 6.0, " sehr müde und ging nach Hause.", "de", 0.7 },
            { 9.0, 10.0, " Ja.", "de", 0.9 },
            { 10.5, 12.0, " Where are you going now?", "en", 0.8 },
        };
        auto ss = splitSentences(segs);
        for (auto& x : ss) std::printf("sentence %.2f-%.2f [%s] %s\n", x.t0, x.t1, x.language.c_str(), x.text.c_str());
        check(ss.size() == 3, "sense: three sentences (a \"Ja.\" is too short)");
        if (ss.size() == 3) {
            check(ss[0].text == "Ich habe am 3. Mai Dr. Huber gesehen.", "sense: no cut after a number or an abbreviation");
            check(ss[1].text == "Er war sehr müde und ging nach Hause." && near(ss[1].t1, 6.0, 0.05) && ss[1].t0 > 3.0 && ss[1].t0 < 4.0,
                  "sense: a sentence over two segments, times spread by characters");
            check(ss[2].language == "en" && near(ss[2].t0, 10.5, 0.1), "sense: the English sentence");
        }
    }
    // ---- speech sense: the helper's answer ----
    {
        std::string why;
        check(parseSenseVerdict("OK", why) == SenseHit::Verdict::Ok, "sense: OK");
        check(parseSenseVerdict(" GRAMMAR: verb ending (\"he go\")\n", why) == SenseHit::Verdict::Grammar && why == "verb ending (\"he go\")", "sense: grammar with reason");
        check(parseSenseVerdict("Nonsense - the sentence stops in the middle", why) == SenseHit::Verdict::Nonsense && why == "the sentence stops in the middle", "sense: nonsense with reason");
        check(parseSenseVerdict("I think it's fine", why) == SenseHit::Verdict::Unclear, "sense: anything else is unclear");
    }


    // ---- sync: offset against a reference, 2-pop and flash, picture events against transients ----
    {
        const double fs = 48000.0;
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> U(-1.0f, 1.0f);
        auto bursts = [&](double seconds, const std::vector<double>& at, float amp) {
            Audio a; a.sampleRate = fs; a.ch.assign(2, std::vector<float>((size_t)(fs * seconds), 0.0f));
            for (double t : at) for (size_t i = 0; i < (size_t)(fs * 0.05); ++i) { const size_t k = (size_t)(t * fs) + i; if (k < a.ch[0].size()) { const float v = amp * U(rng) * std::exp(-(float)i / 600.0f); a.ch[0][k] += v; a.ch[1][k] += v; } }
            for (auto& c : a.ch) for (auto& x : c) x += 0.0005f * U(rng);
            return a;
        };
        std::vector<double> guide, own;
        std::uniform_real_distribution<double> T(1.0, 19.0);
        for (int i = 0; i < 30; ++i) guide.push_back(T(rng));
        for (int i = 0; i < 20; ++i) own.push_back(T(rng));
        const Audio ref = bursts(20.0, guide, 0.5f);
        // the submission: the guide 80 ms (2 frames at 25 fps) late, plus its own sounds
        std::vector<double> late; for (double t : guide) late.push_back(t + 0.080);
        Audio sub = bursts(20.0, late, 0.5f);
        { const Audio extra = bursts(20.0, own, 0.4f); for (size_t c = 0; c < 2; ++c) for (size_t i = 0; i < sub.ch[c].size(); ++i) sub.ch[c][i] += extra.ch[c][i]; }
        const SyncOffset o = audioOffset(ref, sub);
        std::snprintf(buf, sizeof buf, "sync: submission 80 ms late against the guide -> %.1f ms (confidence %.2f)", o.seconds * 1000.0, o.confidence);
        check(o.found && near(o.seconds, 0.080, 0.004), buf);
        const SyncOffset same = audioOffset(ref, ref);
        check(same.found && near(same.seconds, 0.0, 0.002), "sync: the reference against itself -> 0 ms");
        const SyncOffset other = audioOffset(ref, bursts(20.0, own, 0.5f));
        std::snprintf(buf, sizeof buf, "sync: unrelated audio -> no offset claimed (confidence %.2f)", other.confidence);
        check(!other.found, buf);

        // 2-pop: 1 kHz for one frame (40 ms) at 2.0 s, programme from 4 s
        Audio pop = bursts(10.0, { 4.0, 5.5, 7.0 }, 0.5f);
        for (size_t i = 0; i < (size_t)(fs * 0.040); ++i) { const float v = 0.1f * (float)std::sin(2.0 * 3.14159265358979 * 1000.0 * (double)i / fs); pop.ch[0][(size_t)(2.0 * fs) + i] += v; pop.ch[1][(size_t)(2.0 * fs) + i] += v; }
        const double pt = findPop(pop);
        std::snprintf(buf, sizeof buf, "sync: 2-pop at 2.000 s -> %.3f s", pt);
        check(near(pt, 2.0, 0.003), buf);
        check(findPop(bursts(10.0, { 4.0, 5.5 }, 0.5f)) < 0, "sync: no pop in noise bursts");
        check(findPop(sine(fs, 5.0, -20.0)) < 0, "sync: a held 1 kHz tone is not a pop");

        // the picture: black, a flash frame at frame 50 (2.0 s), cuts at 4.0, 5.5 and 7.0 s
        PictureTrack pic; pic.fps = 25.0;
        float level = 20.0f;
        for (int f = 0; f < 250; ++f) {
            float l = level;
            if (f == 50) l = 235.0f;
            if (f == 100 || f == 138 || f == 175) { level += 40.0f; l = level; }
            pic.diff.push_back(pic.luma.empty() ? 0.0f : std::fabs(l - pic.luma.back()) + 0.5f);
            pic.luma.push_back(l);
        }
        check(near(findFlash(pic), 2.0, 1e-6), "sync: flash frame at 2.0 s");
        const auto ev = pictureEvents(pic);
        check(ev.size() == 4 && near(ev[1], 4.0, 1e-6), "sync: picture events at the flash and the three cuts");
        const SyncResult in = analyzeSync(pop, &pic, 0.0, nullptr);
        std::snprintf(buf, sizeof buf, "sync: pop and flash together, cuts on the transients -> %d pairs, %d in sync, %d hints", in.pairs, in.inSync, (int)in.hints.size());
        check(in.hasPicture && near(in.popTime, in.flashTime, 0.005) && in.pairs >= 3 && in.inSync == in.pairs && in.hints.empty(), buf);
        // the same sound three frames late against the picture
        const SyncResult off = analyzeSync(pop, &pic, -0.120, nullptr);
        std::snprintf(buf, sizeof buf, "sync: sound 3 frames late -> pop - flash %.0f ms, %d hints, common offset %.0f frames", (off.popTime - off.flashTime) * 1000.0, (int)off.hints.size(), off.commonFrames);
        check(near(off.popTime - off.flashTime, 0.120, 0.005) && off.hints.size() >= 3 && near(off.hints[0].frames, 3.0, 0.3), buf);
        // movement inside a shot: an object moves for six frames and stops at frames 100, 150 and 200 (4, 6, 8 s); no cuts
        PictureTrack mov; mov.fps = 25.0;
        for (int f = 0; f < 250; ++f) {
            const bool moving = (f > 94 && f <= 100) || (f > 144 && f <= 150) || (f > 194 && f <= 200);
            mov.luma.push_back(60.0f); mov.diff.push_back(moving ? 2.0f : 0.3f); mov.motion.push_back(moving ? 20.0f : 0.5f);
        }
        const auto me = motionEvents(mov);
        std::snprintf(buf, sizeof buf, "sync: movement that stops -> %d events (want the 3 stops at 4, 6, 8 s)", (int)me.size());
        bool stops = true;
        for (double t : { 4.0, 6.0, 8.0 }) stops = stops && std::any_of(me.begin(), me.end(), [t](double e) { return near(e, t, 1e-6); });
        check(stops && me.size() == 3 && pictureEvents(mov).empty(), buf);
        // hits on 4, 6 and 8 s: in sync, then two frames late
        const SyncResult hit = analyzeSync(bursts(10.0, { 4.0, 6.0, 8.0 }, 0.5f), &mov, 0.0, nullptr);
        std::snprintf(buf, sizeof buf, "sync: hits on the stops -> %d content pairs, %d in sync", hit.content.pairs, hit.content.inSync);
        check(hit.content.pairs >= 3 && hit.content.inSync >= 3, buf);
        const SyncResult lateHit = analyzeSync(bursts(10.0, { 4.08, 6.08, 8.08 }, 0.5f), &mov, 0.0, nullptr);
        std::snprintf(buf, sizeof buf, "sync: hits 2 frames after the stops -> %d content hints", (int)lateHit.content.hints.size());
        check(lateHit.content.hints.size() >= 3 && near(lateHit.content.hints[0].frames, 2.0, 0.3), buf);
        // the methods Bernd chose: switching one off leaves the others
        Preset sp; sp.syncCheck = true; sp.syncByContent = false;
        check(!sp.isDisabled("sync") && !sp.isDisabled("syncpop") && !sp.isDisabled("synchint") && sp.isDisabled("synccontent"), "sync: the methods are switched one by one");
        check(sp.isDisabled("syncai") && !Preset().syncByAI, "sync: the AI picture is off unless switched on");
    }
    // ---- the recognisers compared: the picture shows something that makes a sound, is it heard? ----
    {
        check(soundGroup("dog") == "dog" && soundGroup("dog_bark") == "dog" && soundGroup("Glass, Wine") == "glass" && soundGroup("structure").empty(),
              "scene: picture and sound words share one group (dog / dog_bark), other words none");
        // the picture: a dog from 2 to 7 s, a car from 10 to 11 s (too short), a building all the time (makes no sound)
        std::vector<SceneFrame> pic;
        for (int t = 0; t < 15; ++t) {
            SceneFrame f; f.time = t;
            f.labels.push_back({ "structure", 0.9f });
            if (t >= 2 && t < 7) f.labels.push_back({ "dog", t == 4 ? 0.2f : 0.8f });   // one weak frame in the middle
            if (t == 10) f.labels.push_back({ "car", 0.9f });
            pic.push_back(f);
        }
        std::vector<SoundWindow> quiet, barking;
        for (int t = 0; t < 15; ++t) { quiet.push_back({ (double)t, t + 1.0, { { "speech", 0.8f } } }); barking.push_back(quiet.back()); }
        barking[5].labels.push_back({ "dog_bark", 0.7f });
        const auto none = sceneHints(pic, quiet, 0.0);
        char buf[200];
        std::snprintf(buf, sizeof buf, "scene: a dog for 5 s and nothing barks -> %d hint(s), %.0f-%.0f s", (int)none.size(), none.empty() ? -1.0 : none[0].start, none.empty() ? -1.0 : none[0].end);
        check(none.size() == 1 && none[0].group == "dog" && std::abs(none[0].start - 2.0) < 1e-6 && std::abs(none[0].end - 7.0) < 1e-6, buf);
        check(sceneHints(pic, barking, 0.0).empty(), "scene: the dog barks while it is seen -> no hint");
        const auto moved = sceneHints(pic, quiet, 1.5);
        check(moved.size() == 1 && std::abs(moved[0].start - 3.5) < 1e-6, "scene: the picture placed 1.5 s into the file moves the hint with it");
    }
    // ---- the assignment text: delivery rules and criteria ----
    {
        const AssignmentDraft d = parseAssignment(
            "Abgabe Uebung 3: Vertonung der Szene (Video in Moodle)\n"
            "Format: WAV, 48 kHz, 24 Bit, Stereo interleaved\n"
            "Lautheit: \xe2\x88\x92" "23 LUFS, True Peak max. -1 dBTP\n"
            "L\xc3\xa4nge: 1:30 min\n"
            "Bewertung:\n"
            "\xe2\x80\xa2 Technik und Abgabeformat: 4 Punkte\n"
            "- Sounddesign (8 Punkte)\n"
            "3. Mischung 6 P.\n"
            "2 Punkte f\xc3\xbcr Kreativit\xc3\xa4t\n"
            "Gesamt: 20 Punkte\n");
        check(near(d.sampleRate, 48000, 1) && d.bits == 24 && d.channels == 2 && d.stereoFormat == 1, "assignment: 48 kHz, 24 bit, stereo interleaved");
        check(d.hasLufs && near(d.lufs, -23, 1e-9) && d.hasTruePeak && near(d.truePeak, -1, 1e-9), "assignment: -23 LUFS (typographic minus), -1 dBTP");
        check(near(d.lengthSec, 90, 1e-9) && d.material == 1, "assignment: length 1:30 min = 90 s, audio with picture");
        std::snprintf(buf, sizeof buf, "assignment: four criteria and the total 20 (%d criteria, total %.0f)", (int)d.criteria.size(), d.totalPoints);
        check(d.criteria.size() == 4 && near(d.totalPoints, 20, 1e-9) && d.criteria[1].name == "Sounddesign" && near(d.criteria[1].maxPoints, 8, 1e-9)
              && near(d.criteria[2].maxPoints, 6, 1e-9) && d.criteria[3].name == "Kreativit\xc3\xa4t" && !d.criteria[0].checks.empty() && d.criteria[1].checks.empty(), buf);
        Preset p; p.disabledChecks = { "lufs", "tp" };
        applyAssignment(d, p);
        check(near(p.grading.pointsMax, 20, 1e-9) && near(p.grading.passPoints, 11, 1e-9) && p.grading.criteria.size() == 4 && !p.isDisabled("lufs") && near(p.expectedLengthSec, 90, 1e-9) && p.stereoFormat == 1,
              "assignment: applied to the preset (20 points, passed from 11, loudness on)");
        const AssignmentDraft e = parseAssignment("Deliver a 5.1 M&E mix at 48kHz/24-bit, -27 LKFS, true peak -2 dBTP, max. 60 seconds, with the REAPER session.\nMix: 60 %\nSound design: 40 %\n");
        check(e.channels == 6 && e.me && near(e.lufs, -27, 1e-9) && near(e.truePeak, -2, 1e-9) && e.material == 2 && e.lengthSec < 0 && e.criteria.size() == 2 && near(e.criteria[0].maxPoints, 60, 1e-9),
              "assignment (English): 5.1 M&E, -27 LKFS, -2 dBTP, session, a length range is not checked, percent criteria");
        check(parseAssignment("Bitte bis Freitag abgeben. Viel Erfolg!").empty(), "assignment: nothing to read -> empty draft");
        // stereo format check
        Report r; r.sampleRate = 48000; r.channels = 2; r.bitsPerSample = 24;
        Preset q; q.stereoFormat = 2;
        bool warn = false; for (auto& c : evaluate(r, q)) if (c.id == "stfmt") warn = c.status == Status::Warn;
        check(warn, "stereo format: an interleaved file where multi-mono is wanted -> WARN");
    }
    // ---- Moodle names: "Lena Huber" or "Huber Lena"? The students' file names tell ----
    {
        check(nameOrderVote("Aberger Katharina", "Aberger_MusicEdit_B") == 1 && nameOrderVote("Katharina Aberger", "Aberger_Katharina_Ex3") == -1
              && nameOrderVote("Lena Huber", "final_mix_v2") == 0, "names: the file's first word says which word of the Moodle name is the last name");
        std::string f, l;
        splitName("Aberger Katharina", f, l, true);
        check(f == "Katharina" && l == "Aberger", "names: 'Aberger Katharina' with the last name first -> Katharina / Aberger");
        splitName("Anna Maria Huber", f, l);
        check(f == "Anna Maria" && l == "Huber", "names: 'Anna Maria Huber' -> Anna Maria / Huber");
    }
    // ---- criterion keys: the points stay with their criterion when criteria are added, removed or moved ----
    {
        Grading g = Grading::standard();
        check(g.criteria[0].id == "c1" && g.criteria[2].id == "c3", "criteria: keys by position for the standard grading");
        ReviewInput in;
        in.points = { 30, 20, -1 };   // an older review: by position
        alignPoints(g, in);
        check(in.pointsById.count("c1") && in.pointsById["c2"] == 20 && !in.pointsById.count("c3"), "criteria: an older review is read by position");
        // a new criterion in the middle: the points of the others stay where they belong
        Criterion n; n.id = newCriterionId(); n.name = "Sync"; n.maxPoints = 5;
        g.criteria.insert(g.criteria.begin() + 1, n);
        alignPoints(g, in);
        check(in.points.size() == 4 && in.points[0] == 30 && in.points[1] < 0 && in.points[2] == 20, "criteria: inserted in the middle, the points stay with their criterion");
        // removed and back: the points come back
        Criterion gone = g.criteria[2];
        g.criteria.erase(g.criteria.begin() + 2);
        alignPoints(g, in);
        check(in.points.size() == 3 && in.points[0] == 30 && in.points[1] < 0 && in.points[2] < 0, "criteria: removed, the others keep theirs");
        g.criteria.insert(g.criteria.begin(), gone);
        alignPoints(g, in);
        check(in.points[0] == 20 && in.points[1] == 30, "criteria: back (moved to the top), its points come back");
        // a point cleared by hand is gone from the map
        in.points[0] = -1; alignPoints(g, in);
        check(!in.pointsById.count(gone.id), "criteria: a cleared point is forgotten");
        // duplicates and missing keys
        Grading d; d.criteria = { { "x", "A", 1, {} }, { "x", "B", 1, {} }, { "", "C", 1, {} } };
        ensureCriterionIds(d);
        check(d.criteria[0].id == "x" && d.criteria[1].id != "x" && d.criteria[2].id == "c3", "criteria: a key used twice gets a new one");
    }
    // ---- points changed after grading: Bernd's own points scaled along ----
    {
        Grading a = Grading::standard(); a.mode = Grading::Mode::Points; a.pointsMax = 5; a.passPoints = 3; a.pointsRounding = 0.5;
        Grading b = a; b.pointsMax = 10;
        ReviewInput in; in.exercisePoints = 4;
        bool t = false;
        ReviewInput r = rescaledInput(in, a, b, &t);
        check(t && r.exercisePoints == 8, "rescale: 4 of 5 -> 8 of 10");
        check(rescaledPassPoints(a, b) == 6, "rescale: passed from 3 of 5 -> 6 of 10");
        Grading c = a; c.pointsMax = 12;
        check(rescaledInput(in, a, c).exercisePoints == 9.5, "rescale: 4 of 5 -> 9.5 of 12 (rounded to 0.5)");
        ReviewInput none; bool t2 = true; rescaledInput(none, a, b, &t2);
        check(!t2, "rescale: nothing given by hand, nothing touched");
        Grading d = a; d.criteria[1].maxPoints = 60;   // Sound design 30 -> 60
        ReviewInput cr; cr.points = { -1, 15, 20 };
        ReviewInput rc = rescaledInput(cr, a, d, &t);
        check(t && rc.pointsById["c2"] == 30 && rc.pointsById["c3"] == 20, "rescale: a criterion 30 -> 60, its 15 -> 30, the others stay");
    }
    // ---- switching German -> English while MARK runs: the German on screen turns back into the right English ----
    // (the last test here: the table stays loaded only for this block)
    {
        loadTranslations("\"Review\" = \"Prüfen\"\n\"Check it\" = \"Ja, prüfen\"\n\"Marker\" = \"Marker\"\n\"Markers\" = \"Marker\"\n"
                         "\"Mono as stereo\" = \"Mono als Stereo\"\n\"mono as stereo\" = \"Mono als Stereo\"\n");
        check(retranslate("Prüfen", Lang::En) == "Review" && retranslate("Ja, prüfen", Lang::En) == "Check it",
              "language: 'Prüfen' back to 'Review', 'Ja, prüfen' to 'Check it'");
        check(retranslate("Marker", Lang::En) == "Marker", "language: 'Marker' back to the same word, not 'Markers'");
        check(retranslate("Mono als Stereo", Lang::En) == "Mono as stereo", "language: a capital German word comes back with a capital");
        check(retranslate("Review", Lang::De) == "Prüfen", "language: English -> German");
        loadTranslations("");
    }
    std::printf(failures ? "\n%d test(s) FAILED\n" : "\nall tests passed\n", failures);
    return failures ? 1 : 0;
}
