#include "Preset.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mark {

std::vector<Preset> Preset::builtIn() {
    std::vector<Preset> v;
    Preset film;
    film.name = "Film mix (EBU R128, -23 LUFS)";
    v.push_back(film);

    Preset web;
    web.name = "Web / online (-14 LUFS)";
    web.targetLufs = -14.0;
    web.sampleRate = 0.0;
    web.minBits = 16;
    v.push_back(web);

    Preset tv;
    tv.name = "Broadcast short form (-23 LUFS, -3 dBTP)";
    tv.truePeakMax = -3.0;
    tv.truePeakWarn = -1.0;
    v.push_back(tv);
    return v;
}

static std::string fmt(const char* f, double x) { char b[64]; std::snprintf(b, sizeof b, f, x); return b; }

static std::string channelText(int n) {
    if (n == 1) return "Mono";
    if (n == 2) return "Stereo";
    if (n == 6) return "5.1";
    return std::to_string(n) + " channels";
}

std::vector<Check> evaluate(const Report& r, const Preset& p) {
    std::vector<Check> out;
    auto add = [&](const char* id, const char* label, std::string value, Status s, std::string hint) {
        out.push_back({ id, label, std::move(value), std::move(hint), s });
    };

    // ---- file ----
    {
        const std::string v = fmt("%.1f kHz", r.sampleRate / 1000.0);
        if (p.sampleRate <= 0) add("rate", "Sample rate", v, Status::Info, "");
        else if (std::fabs(r.sampleRate - p.sampleRate) < 0.5) add("rate", "Sample rate", v, Status::Pass, "");
        else add("rate", "Sample rate", v, Status::Fail, "Deliver at " + fmt("%.0f", p.sampleRate) + " Hz.");
    }
    if (!r.lossy && r.bitsPerSample > 0) {
        const std::string v = std::to_string(r.bitsPerSample) + " bit";
        if (p.minBits <= 0) add("bits", "Bit depth", v, Status::Info, "");
        else if (r.bitsPerSample >= p.minBits) add("bits", "Bit depth", v, Status::Pass, "");
        else add("bits", "Bit depth", v, Status::Fail, "Deliver at least " + std::to_string(p.minBits) + " bit.");
    } else if (r.lossy) {
        add("bits", "Format", "compressed (MP3/AAC)", Status::Info, "");
    }
    {
        const std::string v = channelText(r.channels);
        if (p.channels <= 0 || r.channels == p.channels) add("channels", "Channels", v, p.channels <= 0 ? Status::Info : Status::Pass, "");
        else add("channels", "Channels", v, Status::Fail, "Deliver " + channelText(p.channels) + ".");
    }
    {
        // length: WAV to the sample, MP3/AAC to one frame (1152 samples) unless the preset allows more
        char v[64];
        const long long s = (long long)std::llround(r.durationSec * 1000.0);
        std::snprintf(v, sizeof v, "%lld:%02lld.%03lld", s / 60000, (s / 1000) % 60, s % 1000);
        if (p.expectedLengthSec <= 0) add("length", "Length", v, Status::Info, "");
        else {
            const double tol = std::max(p.lengthToleranceSec, r.lossy ? 1152.0 / std::max(1.0, r.sampleRate) : 0.5 / std::max(1.0, r.sampleRate));
            const double d = r.durationSec - p.expectedLengthSec;
            if (std::fabs(d) <= tol) add("length", "Length", v, Status::Pass, "");
            else add("length", "Length", v, Status::Fail, (d > 0 ? fmt("%.3f s too long.", d) : fmt("%.3f s too short.", -d)));
        }
    }

    // ---- loudness ----
    if (r.integratedLufs < -900) add("lufs", "Integrated", "silent", Status::Fail, "The file is silent.");
    else {
        const double d = r.integratedLufs - p.targetLufs;
        const std::string v = fmt("%.1f LUFS", r.integratedLufs);
        const std::string hint = std::fabs(d) < 0.05 ? std::string() : fmt(d > 0 ? "%.1f LU too loud." : "%.1f LU too quiet.", std::fabs(d));
        const Status s = std::fabs(d) <= p.passTolLu + 1e-9 ? Status::Pass : (std::fabs(d) <= p.warnTolLu + 1e-9 ? Status::Warn : Status::Fail);
        add("lufs", "Integrated", v, s, s == Status::Pass ? std::string() : hint + fmt(" Target %.0f LUFS.", p.targetLufs));
    }
    {
        const std::string v = r.truePeakDbtp < -900 ? std::string("-inf") : fmt("%.1f dBTP", r.truePeakDbtp);
        const Status s = r.truePeakDbtp <= p.truePeakMax + 1e-9 ? Status::Pass : (r.truePeakDbtp <= p.truePeakWarn + 1e-9 ? Status::Warn : Status::Fail);
        add("tp", "True peak", v, s, s == Status::Pass ? std::string() : fmt("Keep peaks at or below %.1f dBTP.", p.truePeakMax));
    }
    add("lra", "Loudness range", fmt("%.1f LU", r.loudnessRangeLu), Status::Info, "");
    add("stmax", "Max short-term", r.maxShortTermLufs < -900 ? std::string("-") : fmt("%.1f LUFS", r.maxShortTermLufs), Status::Info, "");

    // ---- errors ----
    if (r.clippedRuns == 0) add("clip", "Clipping", "none", Status::Pass, "");
    else add("clip", "Clipping", std::to_string(r.clippedRuns) + (r.clippedRuns == 1 ? " place" : " places"), Status::Fail, "Clipped samples: lower the level before the limiter.");

    if (p.checkSilenceGaps) {
        int gaps = 0; for (const auto& e : r.events) if (e.kind == Event::Kind::SilenceGap) ++gaps;
        if (gaps == 0) add("gaps", "Dropouts", "none", Status::Pass, "");
        else add("gaps", "Dropouts", std::to_string(gaps) + (gaps == 1 ? " gap" : " gaps"), Status::Warn, "Digital silence inside the mix: missing atmo or a cut?");
    }

    // ---- stereo ----
    if (r.channels >= 2) {
        if (r.silentChannel >= 0)
            add("stereo", "Stereo", (r.silentChannel == 0 ? "left silent" : (r.silentChannel == 1 ? "right silent" : "channel " + std::to_string(r.silentChannel + 1) + " silent")), Status::Fail, "One channel is empty.");
        else if (r.identicalChannels)
            add("stereo", "Stereo", "mono as stereo", p.realStereo ? Status::Warn : Status::Info, p.realStereo ? "Left and right are identical." : "");
        else
            add("stereo", "Stereo", "real stereo", Status::Pass, "");
        int phase = 0; for (const auto& e : r.events) if (e.kind == Event::Kind::OutOfPhase) ++phase;
        const std::string v = fmt("%+.2f", r.correlation);
        if (r.correlation < 0.0) add("phase", "Correlation", v, Status::Fail, "Left and right cancel in mono: check polarity.");
        else if (phase > 0) add("phase", "Correlation", v + " (" + std::to_string(phase) + "x neg.)", Status::Warn, "Out-of-phase passages: check them in mono.");
        else add("phase", "Correlation", v, Status::Pass, "");
    }
    return out;
}

Verdict verdictOf(const std::vector<Check>& checks) {
    bool warn = false;
    for (const auto& c : checks) {
        if (c.status == Status::Fail) return Verdict::NeedsCorrection;
        if (c.status == Status::Warn) warn = true;
    }
    return warn ? Verdict::ApprovedWithNotes : Verdict::Approved;
}

const char* verdictText(Verdict v) {
    switch (v) {
        case Verdict::Approved: return "Approved";
        case Verdict::ApprovedWithNotes: return "Approved with notes";
        default: return "Needs correction";
    }
}

} // namespace mark
