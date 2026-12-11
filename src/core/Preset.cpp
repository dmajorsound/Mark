#include "Preset.h"
#include "I18n.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mark {

std::vector<Preset> Preset::builtIn() {
    std::vector<Preset> v;
    Preset film;
    film.name = N("Film mix (EBU R128, -23 LUFS)");   // shown translated (the app translates built-in names)
    v.push_back(film);

    Preset web;
    web.name = N("Web / online (-14 LUFS)");
    web.targetLufs = -14.0;
    web.sampleRate = 0.0;
    web.minBits = 16;
    v.push_back(web);

    Preset surround;
    surround.name = N("5.1 mix (EBU R128, -23 LUFS)");
    surround.channels = 6;
    surround.realStereo = false;
    v.push_back(surround);

    Preset atsc;
    atsc.name = N("ATSC A/85 (-24 LKFS, -2 dBTP)");
    atsc.targetLufs = -24.0;
    atsc.truePeakMax = -2.0;
    atsc.truePeakWarn = -1.0;
    v.push_back(atsc);

    Preset me;
    me.name = N("M&E (music & effects, no dialogue)");
    me.channels = 0;                  // stereo or 5.1
    me.realStereo = false;
    me.checkSilenceGaps = false;      // an M&E has holes where the dialogue was
    me.meCheck = true;
    v.push_back(me);

    Preset tv;
    tv.name = N("Broadcast short form (-23 LUFS, -3 dBTP)");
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
    if (n == 8) return "7.1";
    return trf("{1} channels", n);
}

bool Preset::isDisabled(const std::string& id) const {
    if (id == "music") return !musicCheck;   // the extra analyses are off unless switched on
    if (id == "sense") return !senseCheck;
    // sync: the switch for the whole check, then the methods Bernd chose
    if (id == "sync") return !syncCheck || !syncByReference;
    if (id == "syncpop") return !syncCheck || !syncByPop;
    if (id == "synchint") return !syncCheck || !syncByTransients;
    if (id == "synccontent") return !syncCheck || !syncByContent;
    if (id == "syncai") return !syncCheck || !syncByAI;
    return std::find(disabledChecks.begin(), disabledChecks.end(), id) != disabledChecks.end();
}

std::vector<Check> evaluate(const Report& r, const Preset& p) {
    std::vector<Check> out;
    auto add = [&](const char* id, const char* label, std::string value, Status s, std::string hint) {
        Check c; c.id = id; c.label = tr(label); c.value = std::move(value); c.hint = std::move(hint); c.status = s;
        out.push_back(std::move(c));   // the label in MARK's language
    };

    // ---- file ----
    {
        const std::string v = fmt("%.1f kHz", r.sampleRate / 1000.0);
        if (p.sampleRate <= 0) add("rate", "Sample rate", v, Status::Info, "");
        else if (std::fabs(r.sampleRate - p.sampleRate) < 0.5) add("rate", "Sample rate", v, Status::Pass, "");
        else add("rate", "Sample rate", v, Status::Fail, trf("Deliver at {1} Hz.", fmt("%.0f", p.sampleRate)));
    }
    if (!r.lossy && r.bitsPerSample > 0) {
        const std::string v = std::to_string(r.bitsPerSample) + " bit";
        if (p.minBits <= 0) add("bits", "Bit depth", v, Status::Info, "");
        else if (r.bitsPerSample >= p.minBits) add("bits", "Bit depth", v, Status::Pass, "");
        else add("bits", "Bit depth", v, Status::Fail, trf("Deliver at least {1} bit.", p.minBits));
    } else if (r.lossy) {
        add("bits", "Format", tr("compressed (MP3/AAC)"), Status::Info, "");
    }
    {
        const std::string v = channelText(r.channels);
        if (p.channels <= 0 || r.channels == p.channels) add("channels", "Channels", v, p.channels <= 0 ? Status::Info : Status::Pass, "");
        else add("channels", "Channels", v, Status::Fail, trf("Deliver {1}.", channelText(p.channels)));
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
            else add("length", "Length", v, Status::Fail, (d > 0 ? fmt(tr("%.3f s too long."), d) : fmt(tr("%.3f s too short."), -d)));
        }
    }

    // ---- data instead of sound (Dolby E, AC-3 ... in a channel pair) ----
    if (r.dolbyE.decoded) {
        const auto& d = r.dolbyE;
        const std::string prog = d.programme < (int)d.programmes.size() ? d.programmes[(size_t)d.programme] : std::string("?");
        std::string v = trf("Dolby E {1}, programme {2} ({3})", d.config, d.programme + 1, prog);
        std::string hint = trf("Decoded from ch {1}/{2}, {3} bit", d.pair * 2 + 1, d.pair * 2 + 2, d.bits)
                         + (d.frameRate > 0 ? fmt(", %.3g fps", d.frameRate) : std::string()) + tr(". The checks below measure this programme.")
                         + tr(" Decoded with FFmpeg (not Dolby certified): for checking, not for delivery.");
        if (d.badFrames > 0) {
            add("data", "Dolby E", v + trf(", {1} bad frames", d.badFrames), Status::Fail,
                trf("{1} of {2} frames could not be decoded (damaged stream or a hard edit). ", d.badFrames, d.frames + d.badFrames) + hint);
        } else if (r.truePeakDbtp < -100.0) {
            // frames decoded, but no sound came out: say so plainly, with the numbers needed to find out why
            add("data", "Dolby E", v + tr(", decoded but silent"), Status::Fail,
                trf("{1} frames decoded, all of them silent. ", d.frames) + hint);
        } else add("data", "Dolby E", v, Status::Info, hint);
    } else if (r.dataPair >= 0) {
        const std::string what = r.dataType == 28 ? "Dolby E" : r.dataType == 1 ? "AC-3" : trf("SMPTE 337 data (type {1})", r.dataType);
        // a Dolby E stream that could not be decoded says why (FFmpeg missing, frames unreadable ...)
        const bool failed = r.dataType == 28 && !r.dolbyE.error.empty();
        add("data", "Encoded stream", trf("{1} in ch {2}/{3}, {4} bit", what, r.dataPair * 2 + 1, r.dataPair * 2 + 2, r.dataBits)
                + (failed ? tr(", not decoded") : ""),
            failed ? Status::Warn : Status::Info,
            failed ? trf("Dolby E could not be decoded: {1} Loudness and peaks of this pair are not meaningful.", tr(r.dolbyE.error))
                   : tr("Encoded data, not sound: loudness and peaks of this pair are not meaningful until it is decoded."));
        if (r.channels <= 2) return out;   // the whole file is the stream: no sound to measure
    }

    // ---- loudness ----
    if (r.integratedLufs < -900) add("lufs", "Integrated", tr("silent"), Status::Fail, tr("The file is silent."));
    else if (p.meCheck)   // no dialogue: there is no loudness target to measure against
        add("lufs", "Integrated", fmt("%.1f LUFS", r.integratedLufs), Status::Info, tr("M&E: measured for reference, no target (the dialogue is missing)."));
    else {
        const double d = r.integratedLufs - p.targetLufs;
        const std::string v = fmt("%.1f LUFS", r.integratedLufs);
        const std::string hint = std::fabs(d) < 0.05 ? std::string() : fmt(tr(d > 0 ? "%.1f LU too loud." : "%.1f LU too quiet."), std::fabs(d));
        const Status s = std::fabs(d) <= p.passTolLu + 1e-9 ? Status::Pass : (std::fabs(d) <= p.warnTolLu + 1e-9 ? Status::Warn : Status::Fail);
        add("lufs", "Integrated", v, s, s == Status::Pass ? std::string() : hint + fmt(tr(" Target %.0f LUFS."), p.targetLufs));
    }
    {
        const std::string v = r.truePeakDbtp < -900 ? std::string("-inf") : fmt("%.1f dBTP", r.truePeakDbtp);
        const Status s = r.truePeakDbtp <= p.truePeakMax + 1e-9 ? Status::Pass : (r.truePeakDbtp <= p.truePeakWarn + 1e-9 ? Status::Warn : Status::Fail);
        add("tp", "True peak", v, s, s == Status::Pass ? std::string() : fmt(tr("Keep peaks at or below %.1f dBTP."), p.truePeakMax));
    }
    add("lra", "Loudness range", fmt("%.1f LU", r.loudnessRangeLu), Status::Info, "");
    add("stmax", "Max short-term", r.maxShortTermLufs < -900 ? std::string("-") : fmt("%.1f LUFS", r.maxShortTermLufs), Status::Info, "");

    // ---- errors ----
    if (r.clippedRuns == 0) add("clip", "Clipping", tr("none"), Status::Pass, "");
    else add("clip", "Clipping", trf(r.clippedRuns == 1 ? "{1} place" : "{1} places", r.clippedRuns), Status::Fail, tr("Clipped samples: lower the level before the limiter."));

    if (p.checkSilenceGaps) {
        int gaps = 0; for (const auto& e : r.events) if (e.kind == Event::Kind::SilenceGap) ++gaps;
        if (gaps == 0) add("gaps", "Dropouts", tr("none"), Status::Pass, "");
        else add("gaps", "Dropouts", trf(gaps == 1 ? "{1} gap" : "{1} gaps", gaps), Status::Warn, tr("Digital silence inside the mix: missing atmo or a cut?"));
    }

    // ---- 5.1 and 7.1 ----
    if (r.channels == 6 || r.channels == 8) {
        const bool s71 = r.channels == 8;
        static const char* names[] = { "L", "R", "C", "LFE", "Ls", "Rs", "Lrs", "Rrs" };
        const std::string fmtName = s71 ? "7.1" : "5.1";
        const char* filesLabel = s71 ? "7.1 files" : "5.1 files";
        const std::string all = s71 ? "L, R, C, LFE, Lss, Rss, Lrs, Rrs" : "L, R, C, LFE, Ls, Rs";
        // how it came: interleaved (in which order) or split mono files
        if (r.layout == Audio::Layout::SplitMono) {
            std::string miss;
            for (const auto& m : r.splitMissing) miss += (miss.empty() ? "" : ", ") + m;
            if (!miss.empty()) add("layout", filesLabel, trf("{1} mono files, missing {2}", r.splitFiles, miss), Status::Fail, trf("The set needs {1} files: {2}.", r.channels, all));
            else if (r.splitLengthMismatch) add("layout", filesLabel, trf("{1} mono files, lengths differ", r.channels), Status::Fail, tr("All files of the set must have the same length and sample rate."));
            else add("layout", filesLabel, trf("{1} mono files (split)", r.channels), Status::Pass, "");
        } else if (s71) {
            add("layout", "7.1 order", tr("interleaved, read as L R C LFE Lss Rss Lrs Rrs"), Status::Info, "");
        } else {
            const char* order = r.detectedOrder == 1 ? "ITU/SMPTE (L R C LFE Ls Rs)" : r.detectedOrder == 2 ? tr("film (L C R Ls Rs LFE)") : tr("order unclear");
            const std::string v = trf("interleaved, {1}", order);
            if (r.detectedOrder == 0) add("layout", "5.1 order", v, Status::Info, tr("MARK could not find the LFE; it reads the file as ITU/SMPTE (L R C LFE Ls Rs)."));
            else if (r.detectedOrder == p.surroundOrder) add("layout", "5.1 order", v, Status::Pass, "");
            else add("layout", "5.1 order", v, Status::Warn, tr(p.surroundOrder == 2 ? "Deliver in film order (L C R Ls Rs LFE): check the output path / export setting."
                                                                                 : "Deliver in ITU/SMPTE order (L R C LFE Ls Rs): check the output path / export setting."));
        }
        // LFE: only low end
        if (r.channelPeakDb[3] < -100) add("lfe", "LFE", tr("empty"), Status::Info, "");
        else if (r.lfeHighRatio > 0.08) add("lfe", "LFE", fmt(tr("%.0f %% above 150 Hz"), r.lfeHighRatio * 100.0), Status::Warn, tr("The LFE carries content above 150 Hz: low-pass it (120 Hz)."));
        else add("lfe", "LFE", tr("low end only"), Status::Pass, "");
        // centre and surrounds used?
        if (r.channelPeakDb[2] < -100) add("center", "Center", tr("empty"), Status::Warn, tr("The center is empty: dialogue usually belongs in C."));
        else add("center", "Center", fmt(tr("peak %.1f dBFS"), r.channelPeakDb[2]), Status::Pass, "");
        // (a missing split file is already reported above)
        auto missing = [&](const char* n) { for (auto& m : r.splitMissing) if (m == n) return true; return false; };
        // the surrounds: Ls Rs (5.1), or the side Lss Rss and rear Lrs Rrs (7.1)
        const char* sn[] = { s71 ? "Lss" : "Ls", s71 ? "Rss" : "Rs", "Lrs", "Rrs" };
        std::string empty; int nEmpty = 0; const int nSur = s71 ? 4 : 2;
        for (int k = 0; k < nSur; ++k)
            if (r.channelPeakDb[4 + k] < -100 && !missing(sn[k])) { empty += (empty.empty() ? "" : ", ") + std::string(sn[k]); ++nEmpty; }
        if (nEmpty == nSur) add("surrounds", "Surrounds", tr("empty"), Status::Warn, trf("All surround channels are empty: is this really a {1} mix?", fmtName));
        else if (nEmpty > 0) add("surrounds", "Surrounds", trf("{1} empty", empty), Status::Warn, tr(nEmpty == 1 ? "One surround channel is empty." : "Some surround channels are empty."));
        else add("surrounds", "Surrounds", tr("used"), Status::Pass, "");
        for (int c : { 0, 1 }) if (r.channelPeakDb[c] < -100) add("front", "Front", trf("{1} empty", names[c]), Status::Fail, tr("A front channel is empty."));
        // the ITU stereo downmix
        {
            const std::string v = (r.downmixTruePeakDbtp < -900 ? std::string("-inf") : fmt("%.1f dBTP", r.downmixTruePeakDbtp))
                                + (r.downmixLufs < -900 ? std::string() : fmt(", %.1f LUFS", r.downmixLufs));
            const Status s = r.downmixTruePeakDbtp <= p.truePeakMax + 1e-9 ? Status::Pass : (r.downmixTruePeakDbtp <= p.truePeakWarn + 1e-9 ? Status::Warn : Status::Fail);
            add("downmix", "Stereo downmix", v, s, s == Status::Pass ? std::string() : tr("The stereo downmix (ITU) peaks too high: lower the centre or the surrounds."));
        }
    }

    // ---- stereo ----
    if (r.channels >= 2 && r.channels != 6 && r.channels != 8) {
        // split stereo (Mix.L + Mix.R): both files there, same length?
        if (r.channels == 2 && r.layout == Audio::Layout::SplitMono) {
            if (!r.splitMissing.empty()) add("layout", "Stereo files", trf("1 mono file, missing {1}", r.splitMissing.front()), Status::Fail, tr("The set needs two files: L and R."));
            else if (r.splitLengthMismatch) add("layout", "Stereo files", tr("2 mono files, lengths differ"), Status::Fail, tr("Both files must have the same length and sample rate."));
            else add("layout", "Stereo files", tr("2 mono files (split)"), Status::Pass, "");
        }
        // one interleaved file or multi-mono (a file per channel)? Judged only when the preset names one
        if (r.channels == 2) {
            const bool split = r.layout == Audio::Layout::SplitMono;
            const bool wrong = (p.stereoFormat == 1 && split) || (p.stereoFormat == 2 && !split);
            add("stfmt", "Stereo format", split ? tr("multi-mono (2 files)") : tr("interleaved (1 file)"), wrong ? Status::Warn : (p.stereoFormat == 0 ? Status::Info : Status::Pass),
                wrong ? (p.stereoFormat == 1 ? tr("Wanted: one interleaved stereo file.") : tr("Wanted: multi-mono, one file per channel (L, R).")) : std::string());
        }
        if (r.channels == 2 && !r.splitMissing.empty()) {}   // the missing file is reported above
        else if (r.silentChannel >= 0)
            add("stereo", "Stereo", (r.silentChannel == 0 ? std::string(tr("left silent")) : (r.silentChannel == 1 ? std::string(tr("right silent")) : trf("channel {1} silent", r.silentChannel + 1))), Status::Fail, tr("One channel is empty."));
        else if (r.identicalChannels)
            add("stereo", "Stereo", tr("mono as stereo"), p.realStereo ? Status::Warn : Status::Info, p.realStereo ? tr("Left and right are identical.") : "");
        else
            add("stereo", "Stereo", tr("real stereo"), Status::Pass, "");
    }
    if (r.channels >= 2) {
        int phase = 0; for (const auto& e : r.events) if (e.kind == Event::Kind::OutOfPhase) ++phase;
        const std::string v = fmt("%+.2f", r.correlation);
        if (r.correlation < 0.0) add("phase", "Correlation", v, Status::Fail, tr("Left and right cancel in mono: check polarity."));
        else if (phase > 0) add("phase", "Correlation", v + trf(" ({1}x neg.)", phase), Status::Warn, tr("Out-of-phase passages: check them in mono."));
        else add("phase", "Correlation", v, Status::Pass, "");
    }
    // ---- M&E: voices in a mix that must not have dialogue ----
    if (p.meCheck) {
        const auto& m = r.me;
        if (!m.done) {
            const bool needModels = m.needModels;
            add("me", "Dialogue (M&E)", tr(m.error.empty() ? "not searched yet" : needModels ? "speech models needed" : "not searched"), Status::Info,
                m.error.empty() ? std::string(tr("The voice search runs after the analysis."))
                : needModels ? trf("The M&E check needs its speech models ({1} MB): Download in Findings.", (int)std::lround(m.modelMegabytes)) : tr(m.error));
        } else {
            int fails = 0, notes = 0, singing = 0;
            for (const auto& h : m.hits) {
                if (h.kind == SpeechHit::Kind::Singing) { ++singing; continue; }
                const Status s = meStatus(h, p.meSensitivity);
                if (s == Status::Fail) ++fails; else if (s != Status::Pass) ++notes;
            }
            static const char* level[] = { N("lenient"), N("normal"), N("strict") };
            std::string hint = trf("Voice search ({1}): {2} voice-like stretches separated and listened to", tr(level[std::max(0, std::min(2, p.meSensitivity))]), m.regions)
                             + (singing ? trf(", {1} with singing (allowed)", singing) : std::string()) + ".";
            if (fails) add("me", "Dialogue (M&E)", trf(fails == 1 ? "{1} place with speech" : "{1} places with speech", fails), Status::Fail,
                           tr("Understandable speech in the M&E: see the markers. ") + hint);
            else if (notes) add("me", "Dialogue (M&E)", trf(notes == 1 ? "{1} place with voices" : "{1} places with voices", notes), Status::Info,
                                tr("Voices without understandable words (walla, efforts, breaths): listen to the markers. ") + hint);
            else add("me", "Dialogue (M&E)", tr("no speech found"), Status::Pass, hint);
        }
    }
    // ---- music cut (hints only) ----
    if (p.musicCheck && r.music.done) {
        const auto& m = r.music;
        int jumps = 0, loop = 0;
        for (const auto& h : m.hits) (h.kind == MusicHit::Kind::BeatJump || h.kind == MusicHit::Kind::BarJump ? jumps : loop)++;
        if (!m.rhythmic && jumps == 0)
            add("music", "Music cut", tr("no steady beat"), Status::Info, tr("No passage with a steady beat long enough to check the cuts."));
        else {
            // short (the row is narrow): tempo and the number of hints; the markers say what they are
            std::string v = fmt("%.0f BPM", m.bpm);   // i18n: no
            const int n = jumps + loop;
            v += " · " + (n ? trf(n == 1 ? "{1} hint" : "{1} hints", n) : std::string(tr(m.rhythmic ? "loops cleanly" : "no jumps")));
            add("music", "Music cut", v, Status::Info,
                jumps || loop ? tr("Hints, no points off: listen to the markers (a beat jump can be a cut off the grid; the loop seam is end to start).")
                              : tr("The beat runs on over the cuts and over the loop seam."));
        }
    }
    // ---- speech: sense and grammar (hints only) ----
    if (p.senseCheck) {
        const auto& sr = r.sense;
        if (!sr.done)
            add("sense", "Speech check", tr(sr.error.empty() ? "not checked yet" : sr.needModels ? "language model needed" : "not checked"), Status::Info,
                sr.error.empty() ? std::string(tr("The speech check runs after the analysis."))
                : sr.needModels ? trf("The speech check needs its models ({1} MB): Download in Findings.", (int)std::lround(sr.modelMegabytes)) : tr(sr.error));
        else {
            const int n = (int)sr.sentences.size(), f = sr.flagged();
            add("sense", "Speech check",
                n == 0 ? std::string(tr("no speech found")) : f ? trf("{1} of {2} sentences", f, n)
                                                               : trf(n == 1 ? "{1} sentence, fine" : "{1} sentences, fine", n),
                Status::Info, tr("Sentences the language model doubts (see the markers). Hints from a small language model on this computer, no points off: it can be wrong, and Whisper can mishear."));
        }
    }
    // the checks this preset leaves out
    out.erase(std::remove_if(out.begin(), out.end(), [&](const Check& c) { return p.isDisabled(c.id); }), out.end());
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
        case Verdict::Approved: return tr("Approved");
        case Verdict::ApprovedWithNotes: return tr("Approved with notes");
        default: return tr("Needs correction");
    }
}

} // namespace mark
