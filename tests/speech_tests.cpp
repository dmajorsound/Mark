// MARK speech tests: judging (meStatus), Whisper filler texts, singing vs speech, resampling - and with the real
// models (GitHub build): the voice search finds speech hidden under music and stays quiet on music alone.
// usage: mark_speech_tests [vad model] [demucs model] [whisper model] [speech wav (16-bit PCM, e.g. whisper.cpp's jfk.wav)]
#include "Speech.h"
#include "Preset.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>

using namespace mark;

static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

// a 16-bit PCM WAV, mono mixdown
static bool readWav16(const char* path, std::vector<float>& out, double& fs) {
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (b.size() < 44 || std::memcmp(b.data(), "RIFF", 4) != 0) return false;
    size_t p = 12; int ch = 1, bits = 16;
    while (p + 8 <= b.size()) {
        const uint32_t sz = b[p + 4] | b[p + 5] << 8 | b[p + 6] << 16 | (uint32_t)b[p + 7] << 24;
        if (std::memcmp(&b[p], "fmt ", 4) == 0) { ch = b[p + 10] | b[p + 11] << 8; fs = b[p + 12] | b[p + 13] << 8 | b[p + 14] << 16; bits = b[p + 22] | b[p + 23] << 8; }
        if (std::memcmp(&b[p], "data", 4) == 0 && bits == 16) {
            const size_t n = std::min<size_t>(sz, b.size() - p - 8) / 2 / (size_t)ch;
            out.assign(n, 0.0f);
            for (size_t i = 0; i < n; ++i)
                for (int c = 0; c < ch; ++c) { const size_t o = p + 8 + (i * ch + c) * 2; out[i] += (int16_t)(b[o] | b[o + 1] << 8) / 32768.0f / ch; }
            return true;
        }
        p += 8 + sz + (sz & 1);
    }
    return false;
}

// "music": slow chords of harmonic tones with a little noise, 48 kHz
static std::vector<float> music(size_t n, double fs, unsigned seed) {
    std::vector<float> m(n);
    std::mt19937 rng(seed); std::normal_distribution<float> nd(0.0f, 1.0f);
    const double roots[] = { 130.81, 174.61, 196.0, 146.83 };
    const double tw = 6.283185307179586;
    for (size_t i = 0; i < n; ++i) {
        const double t = i / fs;
        const double r = roots[(size_t)(t / 2.0) % 4];
        double v = 0;
        for (double mul : { 1.0, 1.25, 1.5, 2.0 }) for (int h = 1; h <= 4; ++h) v += std::sin(tw * r * mul * h * t) / (h * 6.0);
        m[i] = (float)(0.12 * v + 0.01 * nd(rng));
    }
    return m;
}

int main(int argc, char** argv) {
    std::printf("voice search: %s\n", speechAvailable() ? "in this build" : "not in this build");

    // ---- judging ----
    {
        SpeechHit w; w.kind = SpeechHit::Kind::Words; w.words = 6; w.confidence = 0.8;
        SpeechHit few = w; few.words = 2; few.confidence = 0.55;
        SpeechHit walla; walla.kind = SpeechHit::Kind::Walla;
        SpeechHit sing; sing.kind = SpeechHit::Kind::Singing;
        check(meStatus(w, 1) == Status::Fail && meStatus(walla, 1) == Status::Info && meStatus(sing, 1) == Status::Pass, "normal: words fail, walla note, singing ignored");
        check(meStatus(w, 0) == Status::Fail && meStatus(few, 0) == Status::Info && meStatus(walla, 0) == Status::Pass, "lenient: only clear sentences fail");
        check(meStatus(walla, 2) == Status::Fail && meStatus(sing, 2) == Status::Pass, "strict: walla fails, singing still allowed");
        check(isWhisperFiller(" Thank you.") && isWhisperFiller("Untertitel der Amara.org-Community") && !isWhisperFiller("Komm schon, mach die Tür auf"),
              "Whisper's inventions are not words");
    }
    // ---- singing vs speech (16 kHz) ----
    {
        const double fs = 16000, tw = 6.283185307179586;
        std::vector<float> sing((size_t)(fs * 4)), talk((size_t)(fs * 4));
        std::mt19937 rng(5); std::uniform_real_distribution<double> u(0, 1);
        double ph = 0, ph2 = 0;
        for (size_t i = 0; i < sing.size(); ++i) {
            const double t = i / fs;
            // held notes of 0.5 s with a gentle vibrato (5.5 Hz, +-20 cents)
            const double note = 220.0 * std::pow(2.0, ((int)(t / 0.5) % 4) * 2 / 12.0) * std::pow(2.0, 0.2 / 12.0 * std::sin(tw * 5.5 * t));
            ph += tw * note / fs;
            double v = 0; for (int h = 1; h <= 5; ++h) v += std::sin(h * ph) / h;
            sing[i] = (float)(0.2 * v);
            // syllables of 120-220 ms gliding in pitch, with short pauses
            const double syl = std::fmod(t, 0.25);
            const double f0 = 110.0 + 80.0 * syl / 0.25 + 30.0 * std::sin(tw * 1.3 * t);
            ph2 += tw * f0 / fs;
            double w = 0; for (int h = 1; h <= 5; ++h) w += std::sin(h * ph2) / h;
            talk[i] = syl < 0.18 ? (float)(0.2 * w) : 0.0f;
        }
        const double s = sustainedPitchShare(sing.data(), sing.size(), fs), tk = sustainedPitchShare(talk.data(), talk.size(), fs);
        std::printf("   held-note share: singing %.2f, speech %.2f\n", s, tk);
        check(s > kSingingShare && tk < kSingingShare, "singing holds notes, speech glides");
    }
    // ---- resampling ----
    {
        std::vector<float> x(48000);
        for (size_t i = 0; i < x.size(); ++i) x[i] = (float)std::sin(6.283185307179586 * 1000.0 * i / 48000.0);
        auto y = resample(x.data(), x.size(), 48000, 16000);
        double e = 0; for (size_t i = 2000; i < 14000; ++i) e += (double)y[i] * y[i];
        const double amp = std::sqrt(2 * e / 12000);
        std::printf("   1 kHz 48k -> 16k: %zu samples, amplitude %.3f\n", y.size(), amp);
        check(y.size() == 16000 && std::abs(amp - 1.0) < 0.02, "resampling keeps level and length");
    }

    // ---- the real models ----
    if (argc > 4 && speechAvailable()) {
        SpeechModelPaths m { argv[1], argv[2], argv[3] };
        std::vector<float> sp; double sfs = 16000;
        if (!readWav16(argv[4], sp, sfs)) { check(false, "speech test file readable"); }
        else {
            const double fs = 48000;
            auto sp48 = resample(sp.data(), sp.size(), sfs, fs);
            // 30 s of music; the speech (about 11 s) placed at 10 s, 6 dB under the music's level
            Audio a; a.sampleRate = fs;
            const size_t n = (size_t)(fs * 30);
            auto mus = music(n, fs, 1);
            a.ch.assign(2, mus);
            for (size_t i = 0; i < sp48.size() && i + (size_t)(fs * 10) < n; ++i)
                for (auto& c : a.ch) c[i + (size_t)(fs * 10)] += 0.5f * sp48[i];
            auto r = runMeCheck(a, m, [](double p, const std::string& w) { std::printf("   %3.0f%% %s\n", p * 100, w.c_str()); });
            std::printf("   done %d, %d regions, %.1f s voice, error '%s'\n", r.done, r.regions, r.voiceSeconds, r.error.c_str());
            int words = 0, sung = 0;
            for (auto& h : r.hits) {
                std::printf("   %.2f-%.2f s  %s%s  %d words  p %.2f  %.1f dB  held %.2f  [%s] %s\n", h.t0, h.t1,
                            h.kind == SpeechHit::Kind::Words ? "WORDS" : h.kind == SpeechHit::Kind::Walla ? "walla" : "singing", h.maybeSung ? " (maybe sung)" : "",
                            h.words, h.confidence, h.vocalDb, h.heldShare, h.language.c_str(), h.text.c_str());
                if (h.kind == SpeechHit::Kind::Words && h.t0 > 9.0 && h.t0 < 22.0) ++words;
                if (h.kind == SpeechHit::Kind::Singing) ++sung;
            }
            check(r.done && words > 0, "speech under music found and understood");
            check(sung == 0, "speech is never taken for singing");

            Audio quiet; quiet.sampleRate = fs; quiet.ch.assign(2, music(n, fs, 2));
            auto q = runMeCheck(quiet, m);
            int wq = 0; for (auto& h : q.hits) if (h.kind == SpeechHit::Kind::Words) ++wq;
            std::printf("   music only: %d regions, %zu hits\n", q.regions, q.hits.size());
            check(q.done && wq == 0, "music alone: no speech");
        }
    }
    std::printf(failures ? "%d FAILED\n" : "all speech tests passed\n", failures);
    return failures ? 1 : 0;
}
