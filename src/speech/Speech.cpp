#include "I18n.h"   // N(): the error texts are translated where they are shown
#include "Speech.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>

#if MARK_HAS_SPEECH
#include "whisper.h"
#include "model.hpp"     // demucs.cpp
#endif

namespace mark {

const std::vector<SpeechModelInfo>& speechModels() {
    static const std::vector<SpeechModelInfo> m = {
        { "vad", "ggml-silero-v6.2.0.bin", "https://huggingface.co/ggml-org/whisper-vad/resolve/main/ggml-silero-v6.2.0.bin", 0.9,
          "Silero VAD (voice activity)" },
        { "demucs", "ggml-model-htdemucs_ft_vocals-4s-f16.bin",
          "https://huggingface.co/datasets/Retrobear/demucs.cpp/resolve/main/ggml-model-htdemucs_ft_vocals-4s-f16.bin", 81.0,
          "Demucs (voice separation)" },
        { "whisper", "ggml-small.bin", "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.bin", 466.0,
          "Whisper small (speech recognition)" },
    };
    return m;
}

const SpeechModelInfo& senseLanguageModel() {
    // Qwen3 4B Instruct 2507 (Apache 2.0), 4-bit: German and English, runs on the Mac's GPU
    static const SpeechModelInfo m { "llm", "Qwen3-4B-Instruct-2507-Q4_K_M.gguf",
        "https://huggingface.co/unsloth/Qwen3-4B-Instruct-2507-GGUF/resolve/main/Qwen3-4B-Instruct-2507-Q4_K_M.gguf", 2500.0,
        "Qwen3 4B (language model)" };
    return m;
}

// ---- resampling: windowed sinc, 16 zero crossings each side (Blackman window) ----
std::vector<float> resample(const float* x, size_t n, double fsIn, double fsOut) {
    if (n == 0 || fsIn <= 0 || fsOut <= 0) return {};
    if (std::abs(fsIn - fsOut) < 1e-9) return std::vector<float>(x, x + n);
    const double ratio = fsOut / fsIn;
    const double fc = std::min(1.0, ratio) * 0.94;          // cutoff relative to the input Nyquist, a little under
    const int half = (int)std::ceil(16.0 / fc);              // taps each side (input samples)
    const size_t outN = (size_t)std::floor((double)n * ratio);
    std::vector<float> y(outN);
    const double pi = 3.14159265358979323846;
    for (size_t k = 0; k < outN; ++k) {
        const double pos = (double)k / ratio;
        const int64_t c = (int64_t)std::floor(pos);
        double acc = 0, wsum = 0;
        for (int64_t j = c - half + 1; j <= c + half; ++j) {
            const double t = pos - (double)j;
            const double u = t / half;                         // -1..1 inside the window
            if (u <= -1.0 || u >= 1.0) continue;
            const double w = 0.42 + 0.5 * std::cos(pi * u) + 0.08 * std::cos(2 * pi * u);
            const double a = pi * fc * t;
            const double s = std::abs(a) < 1e-9 ? 1.0 : std::sin(a) / a;
            const double h = fc * s * w;
            wsum += h;
            if (j >= 0 && j < (int64_t)n) acc += h * x[j];
        }
        y[k] = (float)(wsum > 0 ? acc / wsum : 0.0);
    }
    return y;
}

#if MARK_HAS_SPEECH

bool speechAvailable() { return true; }

namespace {

// the dialogue-carrying mix as mono (VAD, Whisper) or stereo (Demucs): LFE left out, centre and surrounds folded in
struct Folded { std::vector<float> l, r; };
Folded fold(const Audio& a, int64_t from, int64_t to) {
    Folded f;
    const int nc = a.channels();
    from = std::max<int64_t>(0, from); to = std::min<int64_t>(a.length(), to);
    if (to <= from || nc == 0) return f;
    const size_t n = (size_t)(to - from);
    f.l.assign(n, 0.0f); f.r.assign(n, 0.0f);
    for (size_t i = 0; i < n; ++i) {
        const size_t s = (size_t)from + i;
        float l, r;
        if (nc == 1) l = r = a.ch[0][s];
        else if (nc == 6) {   // internal order L R C LFE Ls Rs
            const float c = 0.7071f * a.ch[2][s];
            l = 0.5f * (a.ch[0][s] + c + 0.7071f * a.ch[4][s]);
            r = 0.5f * (a.ch[1][s] + c + 0.7071f * a.ch[5][s]);
        } else {             // stereo, or the first two channels of anything else
            l = a.ch[0][s]; r = a.ch[1][s];
        }
        f.l[i] = l; f.r[i] = r;
    }
    return f;
}

std::vector<float> monoOf(const Folded& f) {
    std::vector<float> m(f.l.size());
    for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (f.l[i] + f.r[i]);
    return m;
}

double rmsDb(const std::vector<float>& x) {
    if (x.empty()) return -120.0;
    double e = 0; for (float v : x) e += (double)v * v;
    return 10.0 * std::log10(e / (double)x.size() + 1e-12);
}

int countWords(const std::string& t) {
    int n = 0; bool in = false;
    for (unsigned char c : t) {
        const bool letter = std::isalpha(c) || c >= 0x80;   // UTF-8 letters (umlauts ...) count as letters
        if (letter && !in) ++n;
        in = letter;
    }
    return n;
}

struct Region { double t0, t1; };

// Silero VAD over the whole file, in 10-minute pieces (keeps memory small). False: the model could not be loaded.
bool findVoices(const Audio& a, const std::string& vadPath, std::vector<Region>& regions,
                const std::function<void(double)>& progress, const std::function<bool()>& stopped) {
    const double fs = a.sampleRate;
    whisper_vad_context_params vcp = whisper_vad_default_context_params();
    vcp.n_threads = std::max(1, (int)std::thread::hardware_concurrency() / 2);
    vcp.use_gpu = false;
    whisper_vad_context* vad = whisper_vad_init_from_file_with_params(vadPath.c_str(), vcp);
    if (!vad) return false;
    whisper_vad_params vp = whisper_vad_default_params();
    vp.threshold = 0.35f;                 // a little more sensitive than the default 0.5: rather listen once too often
    vp.min_speech_duration_ms = 200;
    vp.min_silence_duration_ms = 400;
    vp.max_speech_duration_s = 20.0f;
    vp.speech_pad_ms = 150;
    const int64_t piece = (int64_t)(fs * 600.0), len = a.length();
    for (int64_t s = 0; s < len && !stopped(); s += piece) {
        progress((double)s / (double)len);
        const auto mono16 = resample(monoOf(fold(a, s, s + piece)).data(), (size_t)std::min(piece, len - s), fs, 16000.0);
        if (mono16.size() < 16000) continue;
        whisper_vad_segments* segs = whisper_vad_segments_from_samples(vad, vp, mono16.data(), (int)mono16.size());
        if (!segs) continue;
        for (int i = 0; i < whisper_vad_segments_n_segments(segs); ++i) {
            const double t0 = (double)s / fs + whisper_vad_segments_get_segment_t0(segs, i) * 0.01;   // centiseconds
            const double t1 = (double)s / fs + whisper_vad_segments_get_segment_t1(segs, i) * 0.01;
            if (t1 > t0) regions.push_back({ t0, t1 });
        }
        whisper_vad_free_segments(segs);
    }
    whisper_vad_free(vad);
    return true;
}

} // namespace

MeResult runMeCheck(const Audio& a, const SpeechModelPaths& models, const SpeechProgress& progress, const std::atomic<bool>* cancel) {
    MeResult res;
    auto report = [&](double p, const std::string& what) { if (progress) progress(std::clamp(p, 0.0, 1.0), what); };
    auto stopped = [&] { return cancel && cancel->load(); };
    const double fs = a.sampleRate;
    if (a.channels() == 0 || fs <= 0) { res.error = N("No audio."); return res; }
    whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr);   // quiet

    // ---- 1. Silero VAD over the whole file ----
    std::vector<Region> regions;
    if (!findVoices(a, models.vad, regions, [&](double p) { report(0.15 * p, "Listening for voices"); }, stopped)) {
        res.error = N("The voice activity model (Silero VAD) could not be loaded."); return res;
    }
    if (stopped()) { res.error = N("Stopped."); return res; }
    // join close stretches, cut long ones into 20 s pieces (Demucs and Whisper work in short windows anyway)
    std::sort(regions.begin(), regions.end(), [](const Region& x, const Region& y) { return x.t0 < y.t0; });
    std::vector<Region> joined;
    for (const auto& r : regions) {
        res.voiceSeconds += r.t1 - r.t0;
        if (!joined.empty() && r.t0 - joined.back().t1 < 0.8) joined.back().t1 = std::max(joined.back().t1, r.t1);
        else joined.push_back(r);
    }
    std::vector<Region> work;
    for (const auto& r : joined)
        for (double t = r.t0; t < r.t1; t += 20.0) work.push_back({ t, std::min(r.t1, t + 20.0) });
    res.regions = (int)work.size();
    if (work.empty()) { res.done = true; report(1.0, "No voices found"); return res; }

    // ---- 2. + 3. models for the stretches ----
    report(0.16, "Loading the separation and speech models");
    demucscpp::demucs_model dm;
    if (!demucscpp::load_demucs_model(models.demucs, &dm)) { res.error = N("The voice separation model (Demucs) could not be loaded."); return res; }
    whisper_context_params wcp = whisper_context_default_params();
    wcp.use_gpu = true;   // Metal on the Mac
    whisper_context* wctx = whisper_init_from_file_with_params(models.whisper.c_str(), wcp);
    if (!wctx) { res.error = N("The speech recognition model (Whisper) could not be loaded."); return res; }

    // Demucs runs on two stretches at once (each in its own thread), Whisper then listens to both
    struct Sep { std::vector<float> voice16; double vocalDb = -120; double singing = 0; };
    const size_t batch = 2;
    for (size_t b = 0; b < work.size() && !stopped(); b += batch) {
        const size_t e = std::min(work.size(), b + batch);
        std::vector<Sep> sep(e - b);
        std::vector<std::thread> th;
        for (size_t k = b; k < e; ++k)
            th.emplace_back([&, k] {
                const Region& r = work[k];
                const int64_t s0 = (int64_t)std::floor(std::max(0.0, r.t0 - 0.3) * fs), s1 = (int64_t)std::ceil((r.t1 + 0.3) * fs);
                const Folded f = fold(a, s0, s1);
                auto l = resample(f.l.data(), f.l.size(), fs, demucscpp::SUPPORTED_SAMPLE_RATE);
                auto rr = resample(f.r.data(), f.r.size(), fs, demucscpp::SUPPORTED_SAMPLE_RATE);
                const size_t n = std::min(l.size(), rr.size());
                if (n < 4410) return;
                Eigen::MatrixXf in(2, (Eigen::Index)n);
                for (size_t i = 0; i < n; ++i) { in(0, (Eigen::Index)i) = l[i]; in(1, (Eigen::Index)i) = rr[i]; }
                Eigen::Tensor3dXf out = demucscpp::demucs_inference(dm, in, [](float, const std::string&) {});
                // targets: drums, bass, other, vocals
                std::vector<float> voice(n);
                for (size_t i = 0; i < n; ++i) voice[i] = 0.5f * (out(3, 0, (Eigen::Index)i) + out(3, 1, (Eigen::Index)i));
                Sep& sp = sep[k - b];
                sp.voice16 = resample(voice.data(), voice.size(), demucscpp::SUPPORTED_SAMPLE_RATE, 16000.0);
                sp.vocalDb = rmsDb(sp.voice16);
                sp.singing = sustainedPitchShare(sp.voice16.data(), sp.voice16.size(), 16000.0);
            });
        for (auto& t : th) t.join();

        for (size_t k = b; k < e && !stopped(); ++k) {
            report(0.18 + 0.82 * (double)k / (double)work.size(),
                   "Separating and listening " + std::to_string(k + 1) + " of " + std::to_string(work.size()));
            const Sep& sp = sep[k - b];
            const Region& r = work[k];
            if (sp.voice16.size() < 1600 || sp.vocalDb < -50.0) continue;   // the VAD heard something, but there is no voice in it
            whisper_full_params wp = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
            wp.n_threads = std::max(1, (int)std::thread::hardware_concurrency() / 2);
            wp.language = "auto";
            wp.translate = false;
            wp.no_context = true;
            wp.print_progress = wp.print_realtime = wp.print_timestamps = wp.print_special = false;
            wp.suppress_blank = true;
            wp.suppress_nst = false;   // keep the music notes: Whisper writes "♪" for singing
            wp.temperature = 0.0f;
            wp.no_speech_thold = 0.6f;
            if (whisper_full(wctx, wp, sp.voice16.data(), (int)sp.voice16.size()) != 0) continue;
            std::string text; double psum = 0; int pn = 0; int notes = 0; double first = -1, last = 0;
            const int nseg = whisper_full_n_segments(wctx);
            for (int i = 0; i < nseg; ++i) {
                const std::string st = whisper_full_get_segment_text(wctx, i);
                if (st.find("\xE2\x99\xAA") != std::string::npos || st.find("\xE2\x99\xAB") != std::string::npos) ++notes;   // ♪ ♫
                if (whisper_full_get_segment_no_speech_prob(wctx, i) > 0.6f || isWhisperFiller(st)) continue;
                const int nt = whisper_full_n_tokens(wctx, i);
                for (int j = 0; j < nt; ++j)
                    if (whisper_full_get_token_id(wctx, i, j) < whisper_token_eot(wctx)) { psum += whisper_full_get_token_p(wctx, i, j); ++pn; }
                text += st;
                const double s0 = r.t0 - 0.3 + whisper_full_get_segment_t0(wctx, i) * 0.01, s1 = r.t0 - 0.3 + whisper_full_get_segment_t1(wctx, i) * 0.01;
                if (first < 0) first = s0;
                last = s1;
            }
            SpeechHit h;
            h.t0 = r.t0; h.t1 = r.t1; h.vocalDb = sp.vocalDb;
            const int lid = whisper_full_lang_id(wctx);
            if (lid >= 0) h.language = whisper_lang_str(lid);
            // trim the text, one line
            while (!text.empty() && (text.front() == ' ')) text.erase(text.begin());
            if (text.size() > 120) text = text.substr(0, 117) + "...";
            h.words = countWords(text);
            h.confidence = pn ? psum / pn : 0.0;
            h.heldShare = sp.singing;
            // Singing is left alone - but missing dialogue is worse than one song too many. So:
            //  - Whisper itself heard music notes (it writes "♪" for singing)          -> singing
            //  - held notes and no clear words                                         -> singing
            //  - clear words, even with held notes                                     -> words ("maybe sung": listen)
            const bool wordsClear = h.words >= 2 && h.confidence >= 0.45;
            if (notes > 0 && notes * 2 >= nseg) h.kind = SpeechHit::Kind::Singing;
            else if (wordsClear) {
                h.kind = SpeechHit::Kind::Words; h.text = text;
                h.maybeSung = sp.singing >= kSingingShare;
                if (first >= 0) { h.t0 = std::max(r.t0 - 0.3, first); h.t1 = std::max(h.t0 + 0.2, last); }
            } else if (sp.singing >= kSingingShare) h.kind = SpeechHit::Kind::Singing;
            else h.kind = SpeechHit::Kind::Walla;
            res.hits.push_back(h);
        }
    }
    whisper_free(wctx);
    if (stopped()) { res.error = N("Stopped."); return res; }
    res.done = true;
    report(1.0, "Done");
    return res;
}

SenseResult transcribeSentences(const Audio& a, const std::string& vadPath, const std::string& whisperPath,
                                const SpeechProgress& progress, const std::atomic<bool>* cancel) {
    SenseResult res;
    auto report = [&](double p, const std::string& what) { if (progress) progress(std::clamp(p, 0.0, 1.0), what); };
    auto stopped = [&] { return cancel && cancel->load(); };
    const double fs = a.sampleRate;
    if (a.channels() == 0 || fs <= 0) { res.error = N("No audio."); return res; }
    whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr);
    std::vector<Region> regions;
    if (!findVoices(a, vadPath, regions, [&](double p) { report(0.1 * p, "Listening for voices"); }, stopped)) {
        res.error = N("The voice activity model (Silero VAD) could not be loaded."); return res;
    }
    if (stopped()) { res.error = N("Stopped."); return res; }
    // join stretches with short pauses (a sentence can pause), then pieces of at most 28 s (Whisper hears 30 s)
    std::sort(regions.begin(), regions.end(), [](const Region& x, const Region& y) { return x.t0 < y.t0; });
    std::vector<Region> work;
    for (const auto& r : regions) {
        if (!work.empty() && r.t0 - work.back().t1 < 1.0 && r.t1 - work.back().t0 < 28.0) work.back().t1 = std::max(work.back().t1, r.t1);
        else work.push_back(r);
    }
    if (work.empty()) { res.done = true; report(1.0, "No voices found"); return res; }
    report(0.1, "Loading the speech model");
    whisper_context_params wcp = whisper_context_default_params();
    wcp.use_gpu = true;
    whisper_context* wctx = whisper_init_from_file_with_params(whisperPath.c_str(), wcp);
    if (!wctx) { res.error = N("The speech recognition model (Whisper) could not be loaded."); return res; }
    std::vector<TimedText> segs;
    for (size_t k = 0; k < work.size() && !stopped(); ++k) {
        report(0.1 + 0.9 * (double)k / (double)work.size(), "Writing down " + std::to_string(k + 1) + " of " + std::to_string(work.size()));
        const Region& r = work[k];
        const double pad = 0.25;
        const int64_t s0 = (int64_t)std::floor(std::max(0.0, r.t0 - pad) * fs), s1 = (int64_t)std::ceil((r.t1 + pad) * fs);
        const auto mono16 = resample(monoOf(fold(a, s0, s1)).data(), (size_t)std::max<int64_t>(0, std::min(s1, a.length()) - s0), fs, 16000.0);
        if (mono16.size() < 8000) continue;
        whisper_full_params wp = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        wp.n_threads = std::max(1, (int)std::thread::hardware_concurrency() / 2);
        wp.language = "auto";
        wp.translate = false;
        wp.no_context = true;
        wp.print_progress = wp.print_realtime = wp.print_timestamps = wp.print_special = false;
        wp.suppress_blank = true;
        wp.suppress_nst = true;
        wp.temperature = 0.0f;
        wp.no_speech_thold = 0.6f;
        if (whisper_full(wctx, wp, mono16.data(), (int)mono16.size()) != 0) continue;
        const int lid = whisper_full_lang_id(wctx);
        const std::string lang = lid >= 0 ? whisper_lang_str(lid) : "";
        if (lang != "de" && lang != "en") continue;   // the check knows German and English
        const double base = (double)s0 / fs;
        for (int i = 0; i < whisper_full_n_segments(wctx); ++i) {
            const std::string st = whisper_full_get_segment_text(wctx, i);
            if (whisper_full_get_segment_no_speech_prob(wctx, i) > 0.6f || isWhisperFiller(st)) continue;
            double psum = 0; int pn = 0;
            for (int j = 0; j < whisper_full_n_tokens(wctx, i); ++j)
                if (whisper_full_get_token_id(wctx, i, j) < whisper_token_eot(wctx)) { psum += whisper_full_get_token_p(wctx, i, j); ++pn; }
            TimedText t;
            t.t0 = base + whisper_full_get_segment_t0(wctx, i) * 0.01;
            t.t1 = base + whisper_full_get_segment_t1(wctx, i) * 0.01;
            t.text = st; t.language = lang; t.confidence = pn ? psum / pn : 0.0;
            segs.push_back(t);
        }
    }
    whisper_free(wctx);
    if (stopped()) { res.error = N("Stopped."); return res; }
    res.sentences = splitSentences(segs);
    for (auto& x : res.sentences) x.verdict = SenseHit::Verdict::Unclear;   // the language model judges them next
    report(1.0, "Done");
    return res;
}

std::string dictate(const std::vector<float>& mono, double fs, const std::string& whisperPath, const std::string& language,
                    std::string& error) {
    if (mono.empty() || fs <= 0) { error = N("Nothing was recorded."); return {}; }
    whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr);
    whisper_context_params wcp = whisper_context_default_params();
    wcp.use_gpu = true;
    whisper_context* wctx = whisper_init_from_file_with_params(whisperPath.c_str(), wcp);
    if (!wctx) { error = N("The speech recognition model (Whisper) could not be loaded."); return {}; }
    auto x = resample(mono.data(), mono.size(), fs, 16000.0);
    if (x.size() < 16000) x.resize(16000, 0.0f);   // Whisper wants at least a second
    whisper_full_params wp = whisper_full_default_params(WHISPER_SAMPLING_BEAM_SEARCH);
    wp.n_threads = std::max(1, (int)std::thread::hardware_concurrency() / 2);
    wp.language = language.empty() ? "auto" : language.c_str();
    wp.translate = false;
    wp.no_context = true;
    wp.print_progress = wp.print_realtime = wp.print_timestamps = wp.print_special = false;
    wp.suppress_blank = true;
    wp.suppress_nst = true;
    wp.temperature = 0.0f;
    std::string out;
    if (whisper_full(wctx, wp, x.data(), (int)x.size()) == 0) {
        for (int i = 0; i < whisper_full_n_segments(wctx); ++i) {
            std::string st = whisper_full_get_segment_text(wctx, i);
            if (isWhisperFiller(st)) continue;
            while (!st.empty() && st.front() == ' ') st.erase(st.begin());
            if (st.empty()) continue;
            if (!out.empty()) out += ' ';
            out += st;
        }
    } else error = N("The speech recognition failed.");
    whisper_free(wctx);
    return out;
}

#else   // ---- no speech libraries in this build ----

bool speechAvailable() { return false; }
MeResult runMeCheck(const Audio&, const SpeechModelPaths&, const SpeechProgress&, const std::atomic<bool>*) {
    MeResult r; r.error = N("This build of MARK has no voice search."); return r;
}
SenseResult transcribeSentences(const Audio&, const std::string&, const std::string&, const SpeechProgress&, const std::atomic<bool>*) {
    SenseResult r; r.error = N("This build of MARK has no speech recognition."); return r;
}
std::string dictate(const std::vector<float>&, double, const std::string&, const std::string&, std::string& error) {
    error = N("This build of MARK has no speech recognition."); return {};
}

#endif

} // namespace mark
