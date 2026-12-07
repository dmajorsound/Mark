#include "Markers.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mark {

static std::string fmt1(const char* f, double x) { char b[96]; std::snprintf(b, sizeof b, f, x); return b; }

std::vector<Marker> autoMarkers(const Report& r, const Preset& p, int& nextId) {
    std::vector<Marker> out;
    if (r.dataPair >= 0 && r.channels <= 2) return out;   // a Dolby E / data stream: its "clipping" is data
    for (const auto& e : r.events) {
        Marker m; m.automatic = true; m.time = e.start; m.value = e.value;
        switch (e.kind) {
            case Event::Kind::Clipping:
                m.text = e.count > 1 ? "Clipping (" + std::to_string(e.count) + "x)" : "Clipping";
                m.value = e.count;
                m.status = Status::Fail; m.check = "clip"; m.end = e.end > e.start + 0.05 ? e.end : 0.0; break;
            case Event::Kind::SilenceGap:
                if (!p.checkSilenceGaps) continue;
                m.text = fmt1("Dropout %.1f s", e.end - e.start);
                m.value = e.end - e.start;
                m.status = Status::Warn; m.check = "gaps"; m.end = e.end; break;
            case Event::Kind::OutOfPhase:
                m.text = fmt1("Out of phase (%.2f)", e.value);
                m.status = Status::Warn; m.check = "phase"; m.end = e.end; break;
            default: continue;
        }
        out.push_back(m);
    }
    for (const auto& e : truePeakOvers(r, p.truePeakMax)) {
        // a clipped place is already marked (the stronger finding): no second marker on top of it
        bool clipped = false;
        for (const auto& c : r.events) if (c.kind == Event::Kind::Clipping && e.start <= c.end + 0.5 && e.end >= c.start - 0.5) clipped = true;
        if (clipped) continue;
        Marker m; m.automatic = true; m.time = e.start; m.value = e.value; m.end = e.end > e.start + 0.05 ? e.end + 0.01 : 0.0;
        m.text = fmt1("True peak %+.1f dBTP", std::ceil(e.value * 10.0 - 1e-9) / 10.0 + 0.0);
        if (m.text == "True peak -0.0 dBTP") m.text = "True peak +0.0 dBTP";   // rounded up: -0.96 shows -0.9, not -1.0
        m.status = e.value > p.truePeakWarn ? Status::Fail : Status::Warn;
        m.check = "tp";
        out.push_back(m);
    }
    // M&E: every voice the preset's strictness reports
    if (p.meCheck)
        for (const auto& h : r.me.hits) {
            const Status st = meStatus(h, p.meSensitivity);
            if (st == Status::Pass) continue;
            Marker m; m.automatic = true; m.time = h.t0; m.end = h.t1; m.status = st; m.check = "me";
            m.value = h.confidence;
            m.text = h.kind == SpeechHit::Kind::Words ? std::string(h.maybeSung ? "Speech or singing: \"" : "Speech: \"") + h.text + "\""
                                                      : std::string("Voices (walla, no clear words)");
            out.push_back(m);
        }
    for (double t : r.dolbyE.badTimes) {
        Marker m; m.automatic = true; m.time = t; m.status = Status::Fail; m.check = "data";
        m.text = "Dolby E frame not decoded";
        out.push_back(m);
    }
    std::sort(out.begin(), out.end(), [](const Marker& a, const Marker& b) { return a.time < b.time; });
    for (auto& m : out) m.id = nextId++;
    return out;
}

std::string csvSafe(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == ',') o += ';';
        else if (c == '"') o += '\'';
        else if (c == '\n' || c == '\r' || c == '\t') o += ' ';
        else o += c;
    }
    return o;
}

static std::string reaperTime(double t) {
    // h:mm:ss.mmm, the "Hours:Minutes:Seconds" form REAPER reads back in any project time format
    if (t < 0) t = 0;
    const long long ms = (long long)(t * 1000.0 + 0.5);
    char b[40];
    std::snprintf(b, sizeof b, "%lld:%02lld:%02lld.%03lld", ms / 3600000, (ms / 60000) % 60, (ms / 1000) % 60, ms % 1000);
    return b;
}

std::string reaperCsv(const std::vector<Marker>& markers, double offsetSec) {
    std::vector<const Marker*> v;
    for (const auto& m : markers) if (!m.ignored) v.push_back(&m);
    std::stable_sort(v.begin(), v.end(), [](const Marker* a, const Marker* b) { return a->time < b->time; });
    std::string o = "#,Name,Start,End,Length\n";
    int mi = 1, ri = 1;
    for (const Marker* m : v) {
        const std::string name = csvSafe(m->text);
        if (m->end > m->time) {
            o += "R" + std::to_string(ri++) + "," + name + "," + reaperTime(m->time + offsetSec) + "," + reaperTime(m->end + offsetSec) + "," + reaperTime(m->end - m->time) + "\n";
        } else {
            o += "M" + std::to_string(mi++) + "," + name + "," + reaperTime(m->time + offsetSec) + ",,\n";
        }
    }
    return o;
}

} // namespace mark
