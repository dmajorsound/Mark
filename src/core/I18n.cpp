#include "I18n.h"
#include <atomic>
#include <cctype>
#include <unordered_map>

namespace mark {

static std::atomic<Lang> current { Lang::De };   // MARK starts in German (Bernd's choice); the settings switch it
static std::unordered_map<std::string, std::string>& table() { static std::unordered_map<std::string, std::string> t; return t; }

void setLanguage(Lang l) { current = l; }
Lang language() { return current; }

// one quoted string from position i (after the opening quote); i ends after the closing quote
static bool readQuoted(const std::string& s, size_t& i, std::string& out) {
    out.clear();
    while (i < s.size()) {
        const char c = s[i++];
        if (c == '"') return true;
        if (c == '\\' && i < s.size()) {
            const char e = s[i++];
            out += e == 'n' ? '\n' : e == 't' ? '\t' : e;
        } else out += c;
    }
    return false;
}

int loadTranslations(const std::string& text) {
    auto& t = table();
    t.clear();
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        size_t i = line.find_first_not_of(" \t");
        if (i == std::string::npos || line[i] != '"') continue;   // comments, blank lines
        ++i;
        std::string en, de;
        if (!readQuoted(line, i, en)) continue;
        const size_t q = line.find('"', i);
        if (q == std::string::npos || line.find('=', i) > q) continue;
        i = q + 1;
        if (!readQuoted(line, i, de)) continue;
        if (!de.empty()) t[en] = de;
    }
    return (int)t.size();
}

const char* tr(const char* en) {
    if (current.load() != Lang::De || en == nullptr) return en;
    const auto& t = table();
    const auto it = t.find(en);
    return it == t.end() ? en : it->second.c_str();
}

std::string tr(const std::string& en) { return tr(en.c_str()); }

std::string retranslate(const std::string& shown, Lang to) {
    const auto& t = table();
    if (to == Lang::De) { const auto it = t.find(shown); return it == t.end() ? shown : it->second; }
    static std::unordered_map<std::string, std::string> back;   // German -> English, built once
    if (back.empty() && !t.empty()) {
        // several English texts can share one German word ("Marker" / "Markers", "Stereo" / "stereo").
        // tools/check_i18n.py makes sure they differ only in capitals; the pick is fixed (not the table's
        // random order): the English text that is the same word wins, then the one whose first letter has
        // the German first letter's case, then the alphabetically first
        auto rank = [](const std::string& en, const std::string& de) {
            if (en == de) return 0;
            const bool upEn = !en.empty() && std::isupper((unsigned char)en[0]), upDe = !de.empty() && !std::islower((unsigned char)de[0]);
            return upEn == upDe ? 1 : 2;
        };
        for (const auto& [en, de] : t) {
            const auto it = back.find(de);
            if (it == back.end()) { back.emplace(de, en); continue; }
            const int a = rank(en, de), b = rank(it->second, de);
            if (a < b || (a == b && en < it->second)) it->second = en;
        }
    }
    const auto it = back.find(shown);
    return it == back.end() ? shown : it->second;
}

std::string trf(const char* en, const std::vector<std::string>& args) {
    std::string s = tr(en);
    for (size_t k = 0; k < args.size(); ++k) {
        const std::string key = "{" + std::to_string(k + 1) + "}";
        for (size_t p = s.find(key); p != std::string::npos; p = s.find(key, p + args[k].size())) s.replace(p, key.size(), args[k]);
    }
    return s;
}

} // namespace mark
