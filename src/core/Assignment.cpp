#include "Assignment.h"
#include "I18n.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <regex>
#include <sstream>

namespace mark {

static std::string fmtNum(double v) {
    char b[32];
    if (std::fabs(v - std::round(v)) < 1e-9) std::snprintf(b, sizeof b, "%d", (int)std::lround(v));
    else std::snprintf(b, sizeof b, "%.1f", v);
    return b;
}
static double num(std::string s) {
    s.erase(std::remove(s.begin(), s.end(), ' '), s.end());
    std::replace(s.begin(), s.end(), ',', '.');
    return std::atof(s.c_str());
}
// typographic minus and dashes to "-", the no-break space to a space, tabs to spaces
static std::string normalise(std::string s) {
    auto rep = [&](const char* from, const char* to) { for (size_t p = 0; (p = s.find(from, p)) != std::string::npos; p += std::char_traits<char>::length(to)) s.replace(p, std::char_traits<char>::length(from), to); };
    rep("\xe2\x88\x92", "-"); rep("\xe2\x80\x93", "-"); rep("\xe2\x80\x94", "-"); rep("\xc2\xa0", " "); rep("\xe2\x80\xa2", "-"); rep("\xc2\xb7", "-"); rep("\t", " "); rep("\r", "");
    return s;
}
static std::string trim(std::string s) {
    const char* ws = " \n";
    const size_t a = s.find_first_not_of(ws); if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(ws) - a + 1);
}
static bool has(const std::string& s, const char* pattern) { return std::regex_search(s, std::regex(pattern, std::regex::icase)); }

AssignmentDraft parseAssignment(const std::string& raw) {
    AssignmentDraft d;
    const std::string text = normalise(raw);
    const auto ic = std::regex::icase;
    std::smatch m;

    // ---- delivery ----
    if (std::regex_search(text, m, std::regex(R"((\d{2,3}(?:[.,]\d)?)\s*k\s?hz)", ic))) d.sampleRate = num(m[1]) * 1000.0;
    else if (std::regex_search(text, m, std::regex(R"(\b(44100|48000|88200|96000)\s*hz)", ic))) d.sampleRate = num(m[1]);
    if (d.sampleRate > 0) d.found.push_back(trf("Sample rate {1} kHz", { fmtNum(d.sampleRate / 1000.0) }));
    if (std::regex_search(text, m, std::regex(R"(\b(16|24|32)\s*-?\s*bit)", ic))) { d.bits = (int)num(m[1]); d.found.push_back(trf("Bit depth {1} bit", { fmtNum(d.bits) })); }
    if (has(text, R"(multi-?\s?mono|split\s?mono)")) d.stereoFormat = 2;
    else if (has(text, R"(interleaved)")) d.stereoFormat = 1;
    if (has(text, R"((^|[^\d])5[.,]1([^\d]|$))")) d.channels = 6;
    else if (has(text, R"(\bstereo)") || d.stereoFormat > 0) d.channels = 2;
    else if (has(text, R"(\bmono\b)")) d.channels = 1;
    if (d.channels > 0) d.found.push_back(trf("Channels: {1}", { d.channels == 6 ? "5.1" : d.channels == 2 ? "Stereo" : "Mono" }));
    if (d.stereoFormat > 0) d.found.push_back(d.stereoFormat == 2 ? tr("Stereo format: multi-mono") : tr("Stereo format: interleaved"));

    // ---- loudness ----
    if (std::regex_search(text, m, std::regex(R"((-\s?\d{1,2}(?:[.,]\d)?)\s*(lufs|lkfs))", ic))) { d.hasLufs = true; d.lufs = num(m[1]); }
    else if (has(text, R"(\bR\s?128\b)")) { d.hasLufs = true; d.lufs = -23.0; }
    if (d.hasLufs) d.found.push_back(trf("Loudness {1} LUFS", { fmtNum(d.lufs) }));
    if (std::regex_search(text, m, std::regex(R"((-\s?\d(?:[.,]\d)?)\s*db\s?tp)", ic))
        || std::regex_search(text, m, std::regex(R"(true\s?-?peak[^\n\d-]{0,25}(-\s?\d(?:[.,]\d)?))", ic))) {
        d.hasTruePeak = true; d.truePeak = num(m[1]);
        d.found.push_back(trf("True peak at most {1} dBTP", { fmtNum(d.truePeak) }));
    }

    // ---- length: "Länge: 30 Sekunden", "Dauer 1:30", "length 45 s"; a range ("max. 60 s") is named, not checked ----
    {
        std::istringstream lines(text);
        std::string line;
        const std::regex len(R"((l\S{1,2}nge|dauer|laufzeit|length|duration)[^\n\d]{0,40}(\d{1,3})(?::(\d{2}))?\s*(sekunden|sek\.?|seconds?|secs?\.?|s\b|minuten|minutes?|min\.?)?)", ic);
        while (std::getline(lines, line)) {
            if (!std::regex_search(line, m, len)) continue;
            double sec = num(m[2]);
            const std::string unit = m[4];
            if (m[3].matched) sec = sec * 60.0 + num(m[3]);
            else if (!unit.empty() && (unit[0] == 'm' || unit[0] == 'M')) sec *= 60.0;
            if (sec <= 0) continue;
            d.lengthIsRange = has(line, R"(\b(max|mind|mindestens|h\S{1,2}chstens|ca|circa|etwa|bis|zwischen|at most|at least|about|up to|between)\b)");
            if (d.lengthIsRange) d.found.push_back(trf("Length about {1} s (a range: not checked)", { fmtNum(sec) }));
            else { d.lengthSec = sec; d.found.push_back(trf("Length {1} s", { fmtNum(sec) })); }
            break;
        }
    }

    // ---- what is handed in ----
    if (has(text, R"(reaper|\.rpp\b|\brpp\b|projektdatei|\bsession\b)")) d.material = 2;
    else if (has(text, R"(\b(video|videos|film|bild|picture|quicktime)\b|\.mp4\b|\.mov\b)")) d.material = 1;
    if (d.material == 2) d.found.push_back(tr("Handed in: audio, REAPER session and picture"));
    if (d.material == 1) d.found.push_back(tr("Handed in: audio with picture"));
    if (has(text, R"(\bM\s?(&|\+|and|und)\s?E\b)")) { d.me = true; d.found.push_back(tr("M&E: no dialogue")); }

    // ---- points: "Mix: 8 Punkte", "Sounddesign (6 P.)", "8 Punkte - Mix", "Mix 40 %"; a total line sets the maximum ----
    {
        const std::string unit = R"((punkten|punkte|punkt|pkte?\.?|pt\.?|p\.?|points?|pts\.?|%))";
        const std::regex nameFirst(R"(^(.{2,70}?)\s*[:(\-=]*\s*\(?\s*(?:max\.?\s*)?(\d{1,3}(?:[.,]\d)?)\s*)" + unit + R"(\s*\)?\s*[.;]?$)", ic);
        const std::regex pointsFirst(R"(^\(?(\d{1,3}(?:[.,]\d)?)\s*)" + unit + R"(\)?\s*[:\-=]*\s*(?:f\S{1,2}r\s+|for\s+)?(.{2,70})$)", ic);
        const std::regex bullet(R"(^\s*(?:[-*]|\d{1,2}[.)]|[a-z]\))\s*)", ic);
        std::istringstream lines(text);
        std::string line;
        while (std::getline(lines, line)) {
            line = trim(std::regex_replace(line, bullet, ""));
            if (line.empty()) continue;
            std::string name; double pts = 0;
            if (std::regex_match(line, m, nameFirst)) { name = m[1]; pts = num(m[2]); }
            else if (std::regex_match(line, m, pointsFirst)) { name = m[3]; pts = num(m[1]); }
            else continue;
            name = trim(name);
            while (!name.empty() && (name.back() == ':' || name.back() == '(' || name.back() == '-' || name.back() == ' ' || name.back() == '=')) name.pop_back();
            if (name.empty() || pts <= 0) continue;
            if (has(name, R"(\b(gesamt|insgesamt|total|summe|sum|maximal|erreichbar|gesamtpunkte)\b)") || has(name, R"(^max\.?$)")) { d.totalPoints = pts; continue; }
            Criterion c; c.id = newCriterionId(); c.name = name; c.maxPoints = pts;
            // the technical criterion: the machine checks count here
            if (has(name, R"(techni|format|abgabe|pegel|loudness|lautheit|export|delivery|norm)"))
                c.checks = { "rate", "bits", "channels", "length", "lufs", "tp", "clip", "gaps", "stereo", "stfmt", "phase", "sync", "syncpop", "session", "layout", "lfe", "center", "surrounds", "front", "downmix", "data", "me" };
            d.criteria.push_back(c);
        }
        if (d.totalPoints < 0) {   // "max. 20 Punkte", "insgesamt 20 Punkte" inside a sentence
            if (std::regex_search(text, m, std::regex(R"((?:max\.?|maximal|insgesamt|gesamt|total(?: of)?)\s*(\d{1,3}(?:[.,]\d)?)\s*(?:punkte|punkten|points|pts))", ic))) d.totalPoints = num(m[1]);
        }
        for (auto& c : d.criteria) d.found.push_back(trf("Criterion: {1} ({2})", { c.name, fmtNum(c.maxPoints) }));
        if (d.totalPoints > 0) d.found.push_back(trf("Points (maximum): {1}", { fmtNum(d.totalPoints) }));
    }
    return d;
}

void applyAssignment(const AssignmentDraft& d, Preset& p) {
    auto enable = [&](std::initializer_list<const char*> ids) {
        for (const char* id : ids) p.disabledChecks.erase(std::remove(p.disabledChecks.begin(), p.disabledChecks.end(), std::string(id)), p.disabledChecks.end());
    };
    if (d.sampleRate > 0) { p.sampleRate = d.sampleRate; enable({ "rate" }); }
    if (d.bits > 0) { p.minBits = d.bits; enable({ "bits" }); }
    if (d.channels > 0) { p.channels = d.channels; enable({ "channels" }); }
    if (d.stereoFormat > 0) { p.stereoFormat = d.stereoFormat; enable({ "stfmt" }); }
    if (d.hasLufs) { p.targetLufs = d.lufs; enable({ "lufs", "lra", "stmax" }); }
    if (d.hasTruePeak) { p.truePeakMax = d.truePeak; p.truePeakWarn = std::min(0.0, d.truePeak + 1.0); enable({ "tp" }); }
    if (d.lengthSec > 0) { p.expectedLengthSec = d.lengthSec; enable({ "length" }); }
    if (d.material >= 0) p.material = d.material;
    if (d.me) p.meCheck = true;
    double total = d.totalPoints;
    if (!d.criteria.empty()) {
        p.grading.criteria = d.criteria;
        if (total <= 0) { total = 0; for (auto& c : d.criteria) total += c.maxPoints; }
    }
    if (total > 0) {
        p.grading.mode = Grading::Mode::Points;
        p.grading.pointsMax = total;
        p.grading.passPoints = std::floor(total / 2.0) + 1.0;   // more than half: 3 of 5, 11 of 20
        if (p.grading.passPoints > total) p.grading.passPoints = total;
    }
}

} // namespace mark
