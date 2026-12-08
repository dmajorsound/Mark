#include "I18n.h"
#include "DolbyE.h"
#include <algorithm>

namespace mark {

static uint32_t rb24(const uint8_t* p) { return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]; }

DolbyEHeader parseDolbyEHeader(const uint8_t* buf, size_t size) {
    DolbyEHeader h;
    if (!buf || size < 12) return h;
    const uint32_t hdr = rb24(buf);
    int bits;
    if ((hdr & 0xfffffe) == 0x7888e) bits = 24;
    else if ((hdr & 0xffffe0) == 0x788e0) bits = 20;
    else if ((hdr & 0xfffe00) == 0x78e00) bits = 16;
    else return h;
    const size_t wb = (size_t)(bits + 7) / 8;
    const bool keyPresent = (hdr >> (24 - bits)) & 1;
    size_t pos = wb;
    uint32_t key = 0;
    if (keyPresent) { if (pos + 3 > size) return h; key = rb24(buf + pos) >> (24 - bits); pos += wb; }
    // the metadata words, descrambled, as one bit stream (MSB first): we need its first 28 bits
    auto wordAt = [&](size_t i) -> uint32_t {
        const size_t p = pos + i * wb;
        if (p + 3 > size) return 0;
        uint32_t w = bits == 16 ? ((uint32_t)buf[p] << 8 | buf[p + 1]) : bits == 20 ? rb24(buf + p) >> 4 : rb24(buf + p);
        return (w ^ key) & ((1u << bits) - 1);
    };
    uint64_t acc = 0; int have = 0;
    for (size_t i = 0; have < 28; ++i) { acc = acc << bits | wordAt(i); have += bits; }
    auto field = [&](int from, int len) { return (int)((acc >> (have - from - len)) & ((1u << len) - 1)); };
    const int mtdSize = field(4, 10);
    const int prog = field(14, 6);
    const int fr = field(20, 4);
    static const int rates[] = { 0, 42965, 43008, 44800, 53706, 53760 };
    if (mtdSize == 0 || prog > 23 || fr < 1 || fr > 5) return h;
    static const int chans[] = { 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 6, 6, 6, 6, 6, 6, 6, 4, 4, 4, 4, 8, 8 };
    h.ok = true; h.wordBits = bits; h.progConf = prog; h.channels = chans[prog];
    h.sampleRate = rates[fr];
    static const double fps[] = { 0, 24000.0 / 1001.0, 24.0, 25.0, 30000.0 / 1001.0, 30.0 };
    h.frameRate = fps[fr];
    return h;
}

std::string dolbyEConfigName(int p) {
    static const char* names[] = { "5.1+2", "5.1+1+1", "4+4", "4+2+2", "4+2+1+1", "4+1+1+1+1", "2+2+2+2", "2+2+2+1+1",
                                   "2+2+1+1+1+1", "2+1+1+1+1+1+1", "1+1+1+1+1+1+1+1", "5.1", "4+2", "4+1+1", "2+2+2",
                                   "2+2+1+1", "2+1+1+1+1", "1+1+1+1+1+1", "4", "2+2", "2+1+1", "1+1+1+1", "7.1", "7.1 screen" };
    return p >= 0 && p <= 23 ? names[p] : "?";
}

std::vector<int> dolbyEProgrammeSizes(int p) {
    if (p == 22 || p == 23) return { 8 };
    std::vector<int> out;
    const std::string n = dolbyEConfigName(p);
    size_t i = 0;
    while (i < n.size()) {
        if (n.compare(i, 3, "5.1") == 0) { out.push_back(6); i += 3; }
        else if (n[i] >= '1' && n[i] <= '9') { out.push_back(n[i] - '0'); ++i; }
        else ++i;
    }
    return out;
}

std::string dolbyEProgrammeName(int c) {
    switch (c) {
        case 1: return "Mono";
        case 2: return "Stereo";
        case 4: return "4.0";
        case 6: return "5.1";
        case 8: return "7.1";
        default: return trf("{1} ch", c);
    }
}

Audio dolbyEProgramme(const DolbyEStream& s, int programme) {
    Audio a;
    a.sampleRate = s.all.sampleRate;
    a.bitsPerSample = 24;
    a.tcStartSec = s.all.tcStartSec;
    a.dolbyE = s.info;
    if (programme < 0 || programme >= (int)s.size.size()) programme = 0;
    a.dolbyE.programme = programme;
    if (s.size.empty()) return a;
    for (int c = 0; c < s.size[(size_t)programme]; ++c) {
        const int src = s.firstChannel[(size_t)programme] + c;
        if (src < s.all.channels()) a.ch.push_back(s.all.ch[(size_t)src]);
    }
    return a;
}

Audio takeDolbyEProgramme(DolbyEStream& s, int programme) {
    Audio a;
    a.sampleRate = s.all.sampleRate;
    a.bitsPerSample = 24;
    a.tcStartSec = s.all.tcStartSec;
    a.dolbyE = s.info;
    if (programme < 0 || programme >= (int)s.size.size()) programme = 0;
    a.dolbyE.programme = programme;
    if (s.size.empty()) return a;
    for (int c = 0; c < s.size[(size_t)programme]; ++c) {
        const int src = s.firstChannel[(size_t)programme] + c;
        if (src < s.all.channels()) a.ch.push_back(std::move(s.all.ch[(size_t)src]));
    }
    return a;
}

} // namespace mark
