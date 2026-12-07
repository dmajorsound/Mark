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

    Preset surround;
    surround.name = "5.1 mix (EBU R128, -23 LUFS)";
    surround.channels = 6;
    surround.realStereo = false;
    v.push_back(surround);

    Preset atsc;
    atsc.name = "ATSC A/85 (-24 LKFS, -2 dBTP)";
    atsc.targetLufs = -24.0;
    atsc.truePeakMax = -2.0;
    atsc.truePeakWarn = -1.0;
    v.push_back(atsc);

    Preset me;
    me.name = "M&E (music & effects, no dialogue)";
    me.channels = 0;                  // stereo or 5.1
    me.realStereo = false;
    me.checkSilenceGaps = false;      // an M&E has holes where the dialogue was
    me.meCheck = true;
    v.push_back(me);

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

    // ---- data instead of sound (Dolby E, AC-3 ... in a channel pair) ----
    if (r.dolbyE.decoded) {
        const auto& d = r.dolbyE;
        const std::string prog = d.programme < (int)d.programmes.size() ? d.programmes[(size_t)d.programme] : std::string("?");
        std::string v = "Dolby E " + d.config + ", programme " + std::to_string(d.programme + 1) + " (" + prog + ")";
        std::string hint = "Decoded from ch " + std::to_string(d.pair * 2 + 1) + "/" + std::to_string(d.pair * 2 + 2) + ", " + std::to_string(d.bits) + " bit"
                         + (d.frameRate > 0 ? fmt(", %.3g fps", d.frameRate) : std::string()) + ". The checks below measure this programme."
                         + " Decoded with FFmpeg (not Dolby certified): for checking, not for delivery.";
        if (d.badFrames > 0) {
            add("data", "Dolby E", v + ", " + std::to_string(d.badFrames) + " bad frames", Status::Fail,
                std::to_string(d.badFrames) + " of " + std::to_string(d.frames + d.badFrames) + " frames could not be decoded (damaged stream or a hard edit). " + hint);
        } else add("data", "Dolby E", v, Status::Info, hint);
    } else if (r.dataPair >= 0) {
        const std::string what = r.dataType == 28 ? "Dolby E" : r.dataType == 1 ? "AC-3" : "SMPTE 337 data (type " + std::to_string(r.dataType) + ")";
        // a Dolby E stream that could not be decoded says why (FFmpeg missing, frames unreadable ...)
        const bool failed = r.dataType == 28 && !r.dolbyE.error.empty();
        add("data", "Encoded stream", what + " in ch " + std::to_string(r.dataPair * 2 + 1) + "/" + std::to_string(r.dataPair * 2 + 2) + ", " + std::to_string(r.dataBits) + " bit"
                + (failed ? ", not decoded" : ""),
            failed ? Status::Warn : Status::Info,
            failed ? "Dolby E could not be decoded: " + r.dolbyE.error + " Loudness and peaks of this pair are not meaningful."
                   : "Encoded data, not sound: loudness and peaks of this pair are not meaningful until it is decoded.");
        if (r.channels <= 2) return out;   // the whole file is the stream: no sound to measure
    }

    // ---- loudness ----
    if (r.integratedLufs < -900) add("lufs", "Integrated", "silent", Status::Fail, "The file is silent.");
    else if (p.meCheck)   // no dialogue: there is no loudness target to measure against
        add("lufs", "Integrated", fmt("%.1f LUFS", r.integratedLufs), Status::Info, "M&E: measured for reference, no target (the dialogue is missing).");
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

    // ---- 5.1 ----
    if (r.channels == 6) {
        static const char* names[] = { "L", "R", "C", "LFE", "Ls", "Rs" };
        // how it came: interleaved (in which order) or split mono files
        if (r.layout == Audio::Layout::SplitMono) {
            std::string miss;
            for (const auto& m : r.splitMissing) miss += (miss.empty() ? "" : ", ") + m;
            if (!miss.empty()) add("layout", "5.1 files", std::to_string(r.splitFiles) + " mono files, missing " + miss, Status::Fail, "The set needs six files: L, R, C, LFE, Ls, Rs.");
            else if (r.splitLengthMismatch) add("layout", "5.1 files", "6 mono files, lengths differ", Status::Fail, "All six files must have the same length and sample rate.");
            else add("layout", "5.1 files", "6 mono files (split)", Status::Pass, "");
        } else {
            const char* order = r.detectedOrder == 1 ? "ITU/SMPTE (L R C LFE Ls Rs)" : r.detectedOrder == 2 ? "film (L C R Ls Rs LFE)" : "order unclear";
            const std::string v = std::string("interleaved, ") + order;
            if (r.detectedOrder == 0) add("layout", "5.1 order", v, Status::Info, "MARK could not find the LFE; it reads the file as ITU/SMPTE (L R C LFE Ls Rs).");
            else if (r.detectedOrder == p.surroundOrder) add("layout", "5.1 order", v, Status::Pass, "");
            else add("layout", "5.1 order", v, Status::Warn, std::string("Deliver in ") + (p.surroundOrder == 2 ? "film order (L C R Ls Rs LFE)" : "ITU/SMPTE order (L R C LFE Ls Rs)") + ": check the output path / export setting.");
        }
        // LFE: only low end
        if (r.channelPeakDb[3] < -100) add("lfe", "LFE", "empty", Status::Info, "");
        else if (r.lfeHighRatio > 0.08) add("lfe", "LFE", fmt("%.0f %% above 150 Hz", r.lfeHighRatio * 100.0), Status::Warn, "The LFE carries content above 150 Hz: low-pass it (120 Hz).");
        else add("lfe", "LFE", "low end only", Status::Pass, "");
        // centre and surrounds used?
        if (r.channelPeakDb[2] < -100) add("center", "Center", "empty", Status::Warn, "The center is empty: dialogue usually belongs in C.");
        else add("center", "Center", fmt("peak %.1f dBFS", r.channelPeakDb[2]), Status::Pass, "");
        // (a missing split file is already reported above)
        auto missing = [&](const char* n) { for (auto& m : r.splitMissing) if (m == n) return true; return false; };
        const bool lsEmpty = r.channelPeakDb[4] < -100 && !missing("Ls"), rsEmpty = r.channelPeakDb[5] < -100 && !missing("Rs");
        if (lsEmpty && rsEmpty) add("surrounds", "Surrounds", "empty", Status::Warn, "Ls and Rs are empty: is this really a 5.1 mix?");
        else if (lsEmpty || rsEmpty) add("surrounds", "Surrounds", std::string(lsEmpty ? "Ls" : "Rs") + " empty", Status::Warn, "One surround channel is empty.");
        else add("surrounds", "Surrounds", "used", Status::Pass, "");
        for (int c : { 0, 1 }) if (r.channelPeakDb[c] < -100) add("front", "Front", std::string(names[c]) + " empty", Status::Fail, "A front channel is empty.");
        // the ITU stereo downmix
        {
            const std::string v = (r.downmixTruePeakDbtp < -900 ? std::string("-inf") : fmt("%.1f dBTP", r.downmixTruePeakDbtp))
                                + (r.downmixLufs < -900 ? std::string() : fmt(", %.1f LUFS", r.downmixLufs));
            const Status s = r.downmixTruePeakDbtp <= p.truePeakMax + 1e-9 ? Status::Pass : (r.downmixTruePeakDbtp <= p.truePeakWarn + 1e-9 ? Status::Warn : Status::Fail);
            add("downmix", "Stereo downmix", v, s, s == Status::Pass ? std::string() : "The stereo downmix (ITU) peaks too high: lower the centre or the surrounds.");
        }
    }

    // ---- stereo ----
    if (r.channels >= 2 && r.channels != 6) {
        if (r.silentChannel >= 0)
            add("stereo", "Stereo", (r.silentChannel == 0 ? "left silent" : (r.silentChannel == 1 ? "right silent" : "channel " + std::to_string(r.silentChannel + 1) + " silent")), Status::Fail, "One channel is empty.");
        else if (r.identicalChannels)
            add("stereo", "Stereo", "mono as stereo", p.realStereo ? Status::Warn : Status::Info, p.realStereo ? "Left and right are identical." : "");
        else
            add("stereo", "Stereo", "real stereo", Status::Pass, "");
    }
    if (r.channels >= 2) {
        int phase = 0; for (const auto& e : r.events) if (e.kind == Event::Kind::OutOfPhase) ++phase;
        const std::string v = fmt("%+.2f", r.correlation);
        if (r.correlation < 0.0) add("phase", "Correlation", v, Status::Fail, "Left and right cancel in mono: check polarity.");
        else if (phase > 0) add("phase", "Correlation", v + " (" + std::to_string(phase) + "x neg.)", Status::Warn, "Out-of-phase passages: check them in mono.");
        else add("phase", "Correlation", v, Status::Pass, "");
    }
    // ---- M&E: voices in a mix that must not have dialogue ----
    if (p.meCheck) {
        const auto& m = r.me;
        if (!m.done) {
            const bool needModels = m.error.find("speech models") != std::string::npos;
            add("me", "Dialogue (M&E)", m.error.empty() ? std::string("not searched yet") : needModels ? std::string("speech models needed") : std::string("not searched"), Status::Info,
                m.error.empty() ? std::string("The voice search runs after the analysis.") : m.error);
        } else {
            int fails = 0, notes = 0, singing = 0;
            for (const auto& h : m.hits) {
                if (h.kind == SpeechHit::Kind::Singing) { ++singing; continue; }
                const Status s = meStatus(h, p.meSensitivity);
                if (s == Status::Fail) ++fails; else if (s != Status::Pass) ++notes;
            }
            static const char* level[] = { "lenient", "normal", "strict" };
            std::string hint = std::string("Voice search (") + level[std::max(0, std::min(2, p.meSensitivity))] + "): "
                             + std::to_string(m.regions) + " voice-like stretches separated and listened to"
                             + (singing ? ", " + std::to_string(singing) + " with singing (allowed)" : std::string()) + ".";
            if (fails) add("me", "Dialogue (M&E)", std::to_string(fails) + (fails == 1 ? " place with speech" : " places with speech"), Status::Fail,
                           "Understandable speech in the M&E: see the markers. " + hint);
            else if (notes) add("me", "Dialogue (M&E)", std::to_string(notes) + (notes == 1 ? " place with voices" : " places with voices"), Status::Info,
                                "Voices without understandable words (walla, efforts, breaths): listen to the markers. " + hint);
            else add("me", "Dialogue (M&E)", "no speech found", Status::Pass, hint);
        }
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
