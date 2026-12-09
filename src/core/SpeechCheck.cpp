#include "SpeechCheck.h"
#include "Preset.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace mark {

Status meStatus(const SpeechHit& h, int sensitivity) {
    if (h.kind == SpeechHit::Kind::Singing) return Status::Pass;   // songs stay in an M&E
    const bool words = h.kind == SpeechHit::Kind::Words;
    switch (sensitivity) {
        case 0:   // lenient: a clear sentence fails, a few unsure words are a note, walla is ignored
            if (words) return h.words >= 4 && h.confidence >= 0.75 ? Status::Fail : Status::Info;
            return Status::Pass;
        case 2:   // strict: any voice
            return Status::Fail;
        default:  // normal
            return words ? Status::Fail : Status::Info;
    }
}

// ---- singing or speaking ----
// YIN pitch (de Cheveigné & Kawahara 2002) every 10 ms, then the share of voiced frames that sit in held notes.
double sustainedPitchShare(const float* x, size_t n, double fs) {
    const int win = (int)std::lround(fs * 0.040), hop = (int)std::lround(fs * 0.010);
    const int minLag = (int)(fs / 1000.0), maxLag = (int)(fs / 70.0);
    if (n < (size_t)(win + maxLag) || hop <= 0) return 0.0;
    // loudness gate: frames more than 40 dB under the loudest frame are not counted
    std::vector<double> rms;
    for (size_t s = 0; s + (size_t)(win + maxLag) <= n; s += (size_t)hop) {
        double e = 0; for (int i = 0; i < win; ++i) e += (double)x[s + (size_t)i] * x[s + (size_t)i];
        rms.push_back(std::sqrt(e / win));
    }
    const double peak = rms.empty() ? 0.0 : *std::max_element(rms.begin(), rms.end());
    if (peak < 1e-5) return 0.0;
    std::vector<double> cents(rms.size(), 0.0);   // 0 = unvoiced
    std::vector<double> d((size_t)maxLag + 1);
    for (size_t f = 0; f < rms.size(); ++f) {
        if (rms[f] < peak * 0.01) continue;
        const float* fr = x + f * (size_t)hop;
        // difference function and its cumulative mean normalised form
        d[0] = 1.0;
        double run = 0;
        for (int tau = 1; tau <= maxLag; ++tau) {
            double s = 0;
            for (int i = 0; i < win; ++i) { const double v = (double)fr[i] - fr[i + tau]; s += v * v; }
            run += s;
            d[(size_t)tau] = run > 0 ? s * tau / run : 1.0;
        }
        int best = -1;
        for (int tau = minLag; tau <= maxLag; ++tau)
            if (d[(size_t)tau] < 0.15) { while (tau + 1 <= maxLag && d[(size_t)tau + 1] < d[(size_t)tau]) ++tau; best = tau; break; }
        if (best < 0) continue;   // aperiodic: unvoiced
        // parabolic refinement of the lag
        double lag = best;
        if (best > minLag && best < maxLag) {
            const double a = d[(size_t)best - 1], b = d[(size_t)best], c = d[(size_t)best + 1];
            const double den = a - 2 * b + c;
            if (std::abs(den) > 1e-12) lag += 0.5 * (a - c) / den;
        }
        cents[f] = 1200.0 * std::log2(fs / lag / 55.0) + 1.0;   // +1 so that 0 stays "unvoiced"
    }
    // held notes: runs of voiced frames within +-50 cents of the run's mean, at least 150 ms long
    int voiced = 0, held = 0;
    size_t f = 0;
    while (f < cents.size()) {
        if (cents[f] == 0.0) { ++f; continue; }
        size_t g = f; double sum = 0; int cnt = 0;
        while (g < cents.size() && cents[g] != 0.0 && (cnt == 0 || std::abs(cents[g] - sum / cnt) < 50.0)) { sum += cents[g]; ++cnt; ++g; }
        voiced += cnt;
        if (cnt >= 15) held += cnt;
        f = g;
    }
    return voiced > 0 ? (double)held / voiced : 0.0;
}

bool isWhisperFiller(const std::string& text) {
    std::string t;
    for (char c : text) if (std::isalnum((unsigned char)c) || c == ' ') t += (char)std::tolower((unsigned char)c);
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    while (!t.empty() && t.back() == ' ') t.pop_back();
    static const char* fillers[] = { "thank you", "thanks for watching", "thank you for watching", "you", "bye", "okay",
                                     "vielen dank", "danke", "untertitel", "amaraorg", "untertitelung", "copyright", "subtitles",
                                     "music", "musik", "applause", "laughter", "silence" };
    if (t.empty()) return true;
    for (auto* f : fillers) if (t == f || t.rfind(std::string(f) + " ", 0) == 0 && t.size() < std::string(f).size() + 12) return true;
    return t.find("untertitel") != std::string::npos || t.find("amara") != std::string::npos || t.find("subtitles by") != std::string::npos;
}

SenseHit::Verdict parseSenseVerdict(const std::string& answer, std::string& reason) {
    // the first non-empty line; the model is told to answer in exactly this form
    std::string a = answer;
    const size_t b = a.find_first_not_of(" \t\r\n\"'*`");
    if (b == std::string::npos) { reason.clear(); return SenseHit::Verdict::Unclear; }
    a = a.substr(b);
    const size_t nl = a.find('\n');
    if (nl != std::string::npos) a = a.substr(0, nl);
    std::string up;
    for (char c : a.substr(0, 10)) up += (char)std::toupper((unsigned char)c);
    auto rest = [&](size_t n) {
        std::string x = a.size() > n ? a.substr(n) : std::string();
        const size_t s = x.find_first_not_of(" :.-\t");
        x = s == std::string::npos ? std::string() : x.substr(s);
        while (!x.empty() && (x.back() == ' ' || x.back() == '\r' || x.back() == '"' || x.back() == '*')) x.pop_back();
        return x;
    };
    if (up.rfind("OK", 0) == 0) { reason.clear(); return SenseHit::Verdict::Ok; }
    if (up.rfind("GRAMMAR", 0) == 0) { reason = rest(7); return SenseHit::Verdict::Grammar; }
    if (up.rfind("NONSENSE", 0) == 0) { reason = rest(8); return SenseHit::Verdict::Nonsense; }
    reason = a;
    return SenseHit::Verdict::Unclear;
}

static int wordCount(const std::string& t) {
    int n = 0; bool in = false;
    for (unsigned char c : t) { const bool l = std::isalnum(c) || c >= 0x80; if (l && !in) ++n; in = l; }
    return n;
}

std::vector<SenseHit> splitSentences(const std::vector<TimedText>& segments) {
    std::vector<SenseHit> out;
    SenseHit cur; bool open = false; double confSum = 0, confW = 0, lastEnd = -1e9;
    auto close = [&](double end) {
        if (!open) return;
        std::string t = cur.text;
        while (!t.empty() && t.front() == ' ') t.erase(t.begin());
        while (!t.empty() && t.back() == ' ') t.pop_back();
        cur.text = t.size() > 300 ? t.substr(0, 297) + "..." : t;
        cur.t1 = std::max(cur.t0 + 0.1, end);
        cur.confidence = confW > 0 ? confSum / confW : 0.0;
        if (wordCount(cur.text) >= 3) out.push_back(cur);
        cur = SenseHit(); open = false; confSum = confW = 0;
    };
    static const char* abbrev[] = { "dr", "mr", "mrs", "ms", "st", "nr", "ca", "bzw", "usw", "z.b", "vgl", "etc", "prof", "jr", "sr" };
    for (const auto& s : segments) {
        if (open && (s.t0 - lastEnd > 1.5 || (!s.language.empty() && !cur.language.empty() && s.language != cur.language))) close(lastEnd);
        const std::string& tx = s.text;
        const double span = std::max(0.0, s.t1 - s.t0);
        auto timeAt = [&](size_t i) { return s.t0 + (tx.empty() ? 0.0 : span * (double)i / (double)tx.size()); };
        size_t from = 0;
        for (size_t i = 0; i < tx.size(); ++i) {
            const char c = tx[i];
            if (c != '.' && c != '!' && c != '?') continue;
            if (i + 1 < tx.size() && tx[i + 1] != ' ' && tx[i + 1] != '"' && tx[i + 1] != '.') continue;   // 3.5, z.B.
            if (c == '.') {
                // the word before: a number ("am 3. Mai") or an abbreviation is no sentence end
                size_t w = i; while (w > 0 && tx[w - 1] != ' ') --w;
                std::string word = tx.substr(w, i - w);
                for (auto& ch : word) ch = (char)std::tolower((unsigned char)ch);
                bool skip = !word.empty() && std::isdigit((unsigned char)word.back());
                for (const char* a : abbrev) if (word == a) skip = true;
                if (skip) continue;
            }
            size_t j = i; while (j + 1 < tx.size() && (tx[j + 1] == '.' || tx[j + 1] == '!' || tx[j + 1] == '?' || tx[j + 1] == '"')) ++j;
            const std::string part = tx.substr(from, j + 1 - from);
            if (!open) { cur.t0 = timeAt(from); cur.language = s.language; open = true; }
            cur.text += part;
            confSum += s.confidence * (double)part.size(); confW += (double)part.size();
            close(timeAt(j + 1));
            from = j + 1;
            i = j;
        }
        if (from < tx.size()) {
            const std::string part = tx.substr(from);
            if (part.find_first_not_of(' ') != std::string::npos) {
                if (!open) { cur.t0 = timeAt(from + part.find_first_not_of(' ')); cur.language = s.language; open = true; }
                cur.text += part;
                confSum += s.confidence * (double)part.size(); confW += (double)part.size();
            }
        }
        lastEnd = s.t1;
    }
    close(lastEnd);
    return out;
}

} // namespace mark
