#include "I18n.h"
#include "Markers.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mark {

static std::string fmt1(const char* f, double x) { char b[96]; std::snprintf(b, sizeof b, f, x); return b; }

static std::vector<Marker> autoMarkersAll(const Report& r, const Preset& p, int& nextId);

// the automatic markers of the checks this preset evaluates
std::vector<Marker> autoMarkers(const Report& r, const Preset& p, int& nextId) {
    auto out = autoMarkersAll(r, p, nextId);
    out.erase(std::remove_if(out.begin(), out.end(), [&](const Marker& m) { return !m.check.empty() && p.isDisabled(m.check); }), out.end());
    return out;
}

static std::vector<Marker> autoMarkersAll(const Report& r, const Preset& p, int& nextId) {
    std::vector<Marker> out;
    if (r.dataPair >= 0 && r.channels <= 2) return out;   // a Dolby E / data stream: its "clipping" is data
    for (const auto& e : r.events) {
        Marker m; m.automatic = true; m.time = e.start; m.value = e.value;
        switch (e.kind) {
            case Event::Kind::Clipping:
                m.text = e.count > 1 ? trf("Clipping ({1}x)", e.count) : std::string(tr("Clipping"));
                m.value = e.count;
                m.status = Status::Fail; m.check = "clip"; m.end = e.end > e.start + 0.05 ? e.end : 0.0; break;
            case Event::Kind::SilenceGap:
                if (!p.checkSilenceGaps) continue;
                m.text = fmt1(tr("Dropout %.1f s"), e.end - e.start);
                m.value = e.end - e.start;
                m.status = Status::Warn; m.check = "gaps"; m.end = e.end; break;
            case Event::Kind::OutOfPhase:
                m.text = fmt1(tr("Out of phase (%.2f)"), e.value);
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
        m.text = fmt1(tr("True peak %+.1f dBTP"), std::ceil(e.value * 10.0 - 1e-9) / 10.0 + 0.0);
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
            m.text = h.kind == SpeechHit::Kind::Words ? trf(h.maybeSung ? "Speech or singing: \"{1}\"" : "Speech: \"{1}\"", h.text)
                                                      : std::string(tr("Voices (walla, no clear words)"));
            out.push_back(m);
        }
    // ---- hints (Info): the places worth a listen, not faults ----
    if (p.hintMarkers && r.integratedLufs > -900) {
        // check "hint": they belong to no finding (a finding's timecode jumps to its own faults only)
        auto hint = [&](double t, double end, const std::string& text, const char* check) {
            Marker m; m.automatic = true; m.time = std::max(0.0, t); m.end = end; m.status = Status::Info; m.check = check; (void)check; m.text = text;
            out.push_back(m);
        };
        const auto& st = r.shortTerm;   // st[k]: the 3 s from k * 0.1 s
        auto centre = [](size_t k) { return (double)k * 0.1 + 1.5; };
        // the loudest moment and the highest true peak (when that is not already marked as too high)
        if (!st.empty()) {
            const size_t k = (size_t)(std::max_element(st.begin(), st.end()) - st.begin());
            hint(centre(k), -1.0, fmt1(tr("Loudest moment %.1f LUFS short-term"), st[k]), "hint");
        }
        if (!r.truePeak10ms.empty() && r.truePeakDbtp <= p.truePeakMax) {
            const size_t f = (size_t)(std::max_element(r.truePeak10ms.begin(), r.truePeak10ms.end()) - r.truePeak10ms.begin());
            hint((double)f * 0.01, -1.0, fmt1(tr("Highest true peak %+.1f dBTP"), std::ceil(r.truePeak10ms[f] * 10.0 - 1e-9) / 10.0), "hint");
        }
        // loud and quiet passages: short-term 8 LU over the target for 2 s or more, or 12 LU under it for 5 s or more
        // (not for an M&E: it has no target). Quiet means sound, not silence (above -60 LUFS).
        if (p.loudnessHints && !p.meCheck && !st.empty()) {
            auto passages = [&](bool loud) {
                int count = 0;
                size_t k = 0;
                while (k < st.size() && count < 20) {
                    auto in = [&](size_t i) { return loud ? st[i] > p.targetLufs + 8.0 : (st[i] < p.targetLufs - 12.0 && st[i] > -60.0); };
                    if (!in(k)) { ++k; continue; }
                    size_t e = k; float ext = st[k];
                    while (e < st.size() && in(e)) { ext = loud ? std::max(ext, st[e]) : std::min(ext, st[e]); ++e; }
                    const double len = (double)(e - k) * 0.1;
                    if (len >= (loud ? 2.0 : 5.0)) {
                        hint(centre(k), centre(e - 1), loud ? fmt1(tr("Loud passage, %+.0f LU over the target"), ext - p.targetLufs)
                                                         : fmt1(tr("Quiet passage, %.0f LU under the target"), p.targetLufs - ext), "hint");
                        ++count;
                    }
                    k = e;
                }
            };
            passages(true);
            passages(false);
        }
        // silence at the start / end
        if (r.headSilenceSec >= 0.5 && r.headSilenceSec < r.durationSec) hint(0.0, r.headSilenceSec, fmt1(tr("Silence at the start: %.1f s"), r.headSilenceSec), "hint");
        if (r.tailSilenceSec >= 0.5 && r.tailSilenceSec < r.durationSec) hint(r.durationSec - r.tailSilenceSec, r.durationSec, fmt1(tr("Silence at the end: %.1f s"), r.tailSilenceSec), "hint");
        else if (r.tailSilenceSec < 0.01) hint(std::max(0.0, r.durationSec - 0.5), -1.0, tr("Sound up to the last sample (cut off?)"), "hint");
        // loudness jumps: the short-term level 10 LU higher or lower than 3 s before (a hard cut between scenes),
        // at most one per 3 s. The moment itself: the 100 ms step with the biggest change - for a rise the window's
        // end has just reached the louder sound, for a drop its start has just left the loud part.
        if (p.loudnessHints && st.size() > 30) {
            double lastJump = -10.0; int count = 0;
            for (size_t k = 30; k < st.size() && count < 20; ++k) {
                const float d = st[k] - st[k - 30];
                if (std::abs(d) < 10.0f || st[k] <= -50.0f || st[k - 30] <= -50.0f) continue;
                size_t best = k; float step = 0.0f;
                for (size_t j = k - 29; j <= k; ++j) { const float sj = (st[j] - st[j - 1]) * (d > 0 ? 1.0f : -1.0f); if (sj > step) { step = sj; best = j; } }
                const double t = d > 0 ? (double)best * 0.1 + 3.0 : (double)(best - 1) * 0.1;
                if (t - lastJump < 3.0) continue;
                hint(t, -1.0, fmt1(tr(d > 0 ? "Loudness jump +%.0f LU" : "Loudness drop %.0f LU"), d), "hint");
                lastJump = t; ++count;
                k += 30;   // past this jump
            }
        }
    }
    // ---- music cut: beat jumps and the loop seam (Info: hints, no points off) ----
    if (p.musicCheck)
        for (const auto& h : r.music.hits) {
            Marker m; m.automatic = true; m.time = h.time; m.status = Status::Info; m.check = "music"; m.value = h.value;
            switch (h.kind) {
                // the accuracy with it: the shift in ms, as a share of one beat, and how exact that is
                case MusicHit::Kind::BeatJump: {
                    const std::string ms = fmt1("%.0f", std::fabs(h.value)), pc = fmt1("%.0f", std::fabs(h.share) * 100.0), acc = fmt1("%.0f", h.accuracyMs);
                    if (std::fabs(h.share) >= 0.4) m.text = trf("Music cut on the off-beat: the beat comes {1} ms off ({2} % of a beat, +-{3} ms)", { ms, pc, acc });
                    else m.text = trf(h.value < 0 ? "Music cut off the beat: the beat comes {1} ms early ({2} % of a beat, +-{3} ms)" : "Music cut off the beat: the beat comes {1} ms late ({2} % of a beat, +-{3} ms)", { ms, pc, acc });
                    break; }
                case MusicHit::Kind::BarJump: m.text = trf(h.value < 0 ? "Music cut on the beat, but the bar is {1} beat(s) short (the downbeat moves)" : "Music cut on the beat, but the bar is {1} beat(s) long (the downbeat moves)", { fmt1("%.0f", std::fabs(h.value)) }); break;
                case MusicHit::Kind::LoopBeat: m.text = trf(h.value < 0 ? "Loop: the beat after the seam comes {1} ms early ({2} % of a beat, +-{3} ms)" : "Loop: the beat after the seam comes {1} ms late ({2} % of a beat, +-{3} ms)",
                                                            { fmt1("%.0f", std::fabs(h.value)), fmt1("%.0f", std::fabs(h.share) * 100.0), fmt1("%.0f", h.accuracyMs) }); break;
                case MusicHit::Kind::LoopBars: m.text = trf("Loop: {1} beats long, not whole bars (the downbeat moves every round)", { fmt1("%.0f", h.value) }); break;
                case MusicHit::Kind::LoopClick: m.text = tr("Loop: click at the seam (end to start)"); break;
                case MusicHit::Kind::LoopLevel: m.text = fmt1(tr("Loop: level jump %+.0f dB at the seam"), -h.value); break;
            }
            out.push_back(m);
        }
    // ---- speech: sentences the language model doubts (Info) ----
    if (p.senseCheck && r.sense.done)
        for (const auto& s : r.sense.sentences) {
            if (s.verdict != SenseHit::Verdict::Grammar && s.verdict != SenseHit::Verdict::Nonsense) continue;
            Marker m; m.automatic = true; m.time = s.t0; m.end = s.t1; m.status = Status::Info; m.check = "sense"; m.value = s.confidence;
            std::string said = s.text.size() > 80 ? s.text.substr(0, 77) + "..." : s.text;
            m.text = trf(s.verdict == SenseHit::Verdict::Grammar ? "Grammar: \"{1}\"" : "Sense?: \"{1}\"", said)
                   + (s.reason.empty() ? std::string() : " - " + s.reason)
                   + (s.confidence > 0 && s.confidence < 0.55 ? std::string(tr(" (maybe misheard)")) : std::string());
            out.push_back(m);
        }
    for (double t : r.dolbyE.badTimes) {
        Marker m; m.automatic = true; m.time = t; m.status = Status::Fail; m.check = "data";
        m.text = tr("Dolby E frame not decoded");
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
