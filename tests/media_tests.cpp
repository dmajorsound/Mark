// MARK media tests: the Dolby E frame header, the SMPTE 337 burst extraction and (with FFmpeg and a real stream)
// the decoding.  usage: mark_media_tests [raw s337m stream] [reference s16le pcm of FFmpeg's decoder]
#include <cstdlib>
#include "Media.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>

using namespace mark;

static int failures = 0;
static void check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

static std::vector<uint8_t> readAll(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    std::printf("media: %s\n", mediaAvailable() ? mediaVersion().c_str() : "not in this build");

    // ---- a 20-bit Dolby E header with a scramble key: 5.1+2 at 25 fps ----
    {
        const uint32_t key = 0x5A5A5;
        // metadata bit stream: 4 bits, mtd_size 10, (the same 14 again, skipped), prog_conf 6, fr_code 4, fr_code_orig 4
        uint64_t bitsv = 0; int n = 0;
        auto put = [&](uint32_t v, int len) { bitsv = bitsv << len | (v & ((1u << len) - 1)); n += len; };
        put(0, 4); put(100, 10); put(0, 6 /* prog_conf 0 */); put(3, 4 /* 25 fps */); put(3, 4); put(0, 40 - n);
        std::vector<uint8_t> buf;
        auto w20 = [&](uint32_t w) { uint32_t c = (w & 0xFFFFF) << 4; buf.push_back((uint8_t)(c >> 16)); buf.push_back((uint8_t)(c >> 8)); buf.push_back((uint8_t)c); };
        w20(0x0788E | 1);   // sync, key present
        w20(key);
        w20((uint32_t)(bitsv >> 20) ^ key); w20((uint32_t)(bitsv & 0xFFFFF) ^ key);
        for (int i = 0; i < 4; ++i) w20(0);
        const auto h = parseDolbyEHeader(buf.data(), buf.size());
        check(h.ok && h.wordBits == 20 && h.progConf == 0 && h.channels == 8 && std::fabs(h.frameRate - 25.0) < 1e-9 && h.sampleRate == 44800,
              "Dolby E header: 20 bit, scrambled, 5.1+2, 25 fps");
        check(dolbyEConfigName(0) == "5.1+2" && dolbyEProgrammeSizes(0) == std::vector<int>({ 6, 2 }) && dolbyEProgrammeSizes(5) == std::vector<int>({ 4, 1, 1, 1, 1 })
              && dolbyEProgrammeSizes(22) == std::vector<int>({ 8 }), "programme configurations");
    }

    // ---- bursts out of a 16-bit carrier ----
    {
        Audio a; a.sampleRate = 48000; a.bitsPerSample = 16;
        a.ch.assign(2, std::vector<float>(48000 / 25 * 4, 0.0f));
        auto put16 = [&](size_t i, int ch, int v) { int16_t s = (int16_t)v; a.ch[(size_t)ch][i] = (float)s / 32768.0f; };
        for (int f = 0; f < 4; ++f) {
            const size_t s0 = (size_t)f * 1920 + 10;
            put16(s0, 0, 0xF872); put16(s0, 1, 0x4E1F); put16(s0 + 1, 0, 28); put16(s0 + 1, 1, 1000);
            put16(s0 + 2, 0, 0x078E); put16(s0 + 2, 1, 0x1234 + f);
        }
        auto ds = findSmpte337(a);
        auto b = extractSmpte337(a, 0, 16);
        check(ds.pair == 0 && ds.bits == 16 && ds.type == 28, "16-bit Dolby E carrier found");
        check(b.size() == 4 && b[0].sample == 10 && b[1].sample == 1930 && b[0].payload.size() == 1918u * 4u
              && b[0].payload[0] == 0x07 && b[0].payload[1] == 0x8E && b[1].payload[2] == 0x12 && b[1].payload[3] == 0x35,
              "bursts: position and payload (big-endian words after Pa Pb Pc Pd)");
    }

    // ---- a real stream (FFmpeg's test sample) ----
    if (argc > 1 && mediaAvailable()) {
        const auto raw = readAll(argv[1]);
        Audio car; car.sampleRate = 48000;
        DataStream ds;
        for (int bytes : { 2, 3 }) {
            const size_t frames = raw.size() / (size_t)(bytes * 2);
            car.ch.assign(2, std::vector<float>(frames));
            for (size_t i = 0; i < frames; ++i)
                for (int c = 0; c < 2; ++c) {
                    const uint8_t* p = raw.data() + (i * 2 + (size_t)c) * (size_t)bytes;
                    int32_t v = bytes == 2 ? (int32_t)(int16_t)(p[0] | p[1] << 8) << 8 : (int32_t)(p[0] | p[1] << 8 | p[2] << 16);
                    if (v >= 0x800000) v -= 0x1000000;
                    car.ch[(size_t)c][i] = (float)((double)v / 8388608.0);
                }
            ds = findSmpte337(car);
            if (ds.pair >= 0) { car.bitsPerSample = bytes * 8; break; }
        }
        std::printf("stream: pair %d, %d bit, type %d, %.2f s\n", ds.pair, ds.bits, ds.type, car.length() / 48000.0);
        check(ds.pair == 0 && ds.type == 28, "real stream: Dolby E found");
        DolbyEStream st; std::string err;
        const bool ok = decodeDolbyE(car, ds.pair, ds.bits, st, err);
        std::printf("decoded: %s config %s, %d frames, %d bad, %.3f fps, %d ch %s\n", ok ? "yes" : "no", st.info.config.c_str(), st.info.frames,
                    st.info.badFrames, st.info.frameRate, st.all.channels(), err.c_str());
        check(ok && st.info.frames > 10 && st.info.badFrames == 0, "real stream decoded, no bad frames");
        if (ok && argc > 2) {
            // FFmpeg's own decoder output (s16le at the decoder rate): the levels per channel must agree
            const auto ref = readAll(argv[2]);
            const int nch = st.all.channels();
            const size_t rn = ref.size() / 2 / (size_t)nch;
            bool same = rn > 0;
            for (int c = 0; c < nch; ++c) {
                double er = 0, em = 0;
                for (size_t i = 0; i < rn; ++i) { const double v = (int16_t)(ref[(i * nch + c) * 2] | ref[(i * nch + c) * 2 + 1] << 8) / 32768.0; er += v * v; }
                for (float v : st.all.ch[(size_t)c]) em += (double)v * v;
                const double lr = 10 * std::log10(er / (double)rn + 1e-20), lm = 10 * std::log10(em / (double)st.all.length() * (car.length() / (double)(st.info.frames * 1920)) + 1e-20);
                std::printf("   ch %d: reference %.2f dB, MARK %.2f dB\n", c + 1, lr, lm);
                if (er > 1e-12 && std::fabs(lr - lm) > 0.5) same = false;
            }
            check(same, "real stream: the same levels as FFmpeg's reference decode");
        }
        Audio p = dolbyEProgramme(st, 0);
        check(p.channels() == (st.size.empty() ? 0 : st.size[0]) && p.dolbyE.decoded, "programme 1 as MARK audio");
        // a long master (the sample repeated to MARK_LONG_MINUTES, default 20): 0.5.0 resampled it in one call,
        // which failed on long files and left silence. Every minute must carry sound.
        if (ok) {
            const char* env = std::getenv("MARK_LONG_MINUTES");
            const double minutes = env ? std::atof(env) : 20.0;
            const int64_t one = (car.length() / 1920) * 1920;   // whole frames of the sample
            const int64_t total = (int64_t)(minutes * 60.0 * 48000.0) / one * one;
            Audio lng; lng.sampleRate = 48000; lng.bitsPerSample = car.bitsPerSample;
            lng.ch.assign(2, std::vector<float>((size_t)total));
            for (int c = 0; c < 2; ++c)
                for (int64_t i = 0; i < total; i += one) std::copy(car.ch[(size_t)c].begin(), car.ch[(size_t)c].begin() + one, lng.ch[(size_t)c].begin() + i);
            car = Audio();
            DolbyEStream ls; std::string lerr;
            const bool lok = decodeDolbyE(lng, ds.pair, ds.bits, ls, lerr);
            int silentMinutes = 0;
            if (lok)
                for (int64_t m0 = 0; m0 + 48000 * 60 <= total; m0 += 48000 * 60) {
                    double e = 0;
                    for (int64_t i = m0; i < m0 + 48000 * 60; ++i) e += (double)ls.all.ch[0][(size_t)i] * ls.all.ch[0][(size_t)i];
                    if (e < 1e-6) ++silentMinutes;
                }
            std::printf("long master: %.1f min, %s, %d frames, %d bad, %d silent minutes %s\n", total / 48000.0 / 60.0, lok ? "decoded" : "failed",
                        ls.info.frames, ls.info.badFrames, silentMinutes, lerr.c_str());
            check(lok && silentMinutes == 0, "long master: sound in every minute");
        }
    }
    std::printf(failures ? "%d FAILED\n" : "all media tests passed\n", failures);
    return failures ? 1 : 0;
}
