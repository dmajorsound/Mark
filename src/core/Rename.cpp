#include "I18n.h"
#include "Rename.h"
#include <algorithm>
#include <cctype>
#include <map>
#include <regex>
#include <set>

namespace mark {

// ---- UTF-8: trimming counts characters, not bytes (umlauts are two bytes) ----
static std::vector<std::string> chars(const std::string& s) {
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        const size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        out.push_back(s.substr(i, n));
        i += n;
    }
    return out;
}
static std::string join(const std::vector<std::string>& v, size_t from, size_t to) {
    std::string s;
    for (size_t i = from; i < to && i < v.size(); ++i) s += v[i];
    return s;
}
static std::string lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }

static std::string pad(int v, int digits) {
    std::string s = std::to_string(v);
    while ((int)s.size() < digits) s = "0" + s;
    return s;
}

std::string safeFileName(const std::string& s) {
    std::string o;
    for (char c : s) o += std::string("/\\:*?\"<>|").find(c) != std::string::npos || (unsigned char)c < 32 ? '_' : c;
    while (!o.empty() && (o.back() == '.' || o.back() == ' ')) o.pop_back();
    while (!o.empty() && o.front() == ' ') o.erase(o.begin());
    return o;
}

static std::string applyOne(const RenameRule& r, const std::string& name, const RenameInput& in, int index) {
    switch (r.type) {
        case RenameRule::Type::TrimStart: {
            const auto c = chars(name);
            return r.count <= 0 ? name : join(c, (size_t)std::min<int>(r.count, (int)c.size()), c.size());
        }
        case RenameRule::Type::TrimEnd: {
            const auto c = chars(name);
            return r.count <= 0 ? name : join(c, 0, c.size() - (size_t)std::min<int>(r.count, (int)c.size()));
        }
        case RenameRule::Type::RemoveMoodle: {
            // Moodle puts "<full name>_<id>_assignsubmission_<plugin>_" in front of every submitted file
            static const std::regex moodle("^.*?_[0-9]+_assignsubmission_[A-Za-z]+_?");
            return std::regex_replace(name, moodle, "", std::regex_constants::format_first_only);
        }
        case RenameRule::Type::Replace: {
            if (r.text.empty()) return name;
            std::string pat;
            for (char c : r.text) {
                if (r.wildcards && c == '*') pat += ".*";
                else if (r.wildcards && c == '?') pat += ".";
                else if (std::string("\\^$.|?*+()[]{}").find(c) != std::string::npos) { pat += '\\'; pat += c; }
                else pat += c;
            }
            std::string with;   // "$" in the replacement is literal text
            for (char c : r.with) { if (c == '$') with += "$$"; else with += c; }
            try {
                auto flags = std::regex::ECMAScript;
                if (!r.matchCase) flags |= std::regex::icase;
                return std::regex_replace(name, std::regex(pat, flags), with);
            } catch (...) { return name; }
        }
        case RenameRule::Type::Prefix: return r.text + name;
        case RenameRule::Type::Suffix: return name + r.text;
        case RenameRule::Type::Number: {
            const std::string n = pad(r.count + index, std::max(1, r.digits));
            const std::string sep = r.text;
            return r.atEnd ? name + sep + n : n + sep + name;
        }
        case RenameRule::Type::Schema: {
            std::string out;
            const std::string& p = r.text;
            for (size_t i = 0; i < p.size(); ++i) {
                if (p[i] == '{') {
                    const size_t e = p.find('}', i);
                    if (e != std::string::npos) {
                        const std::string key = lower(p.substr(i + 1, e - i - 1));
                        std::string v; bool known = true;
                        if (key == "name") v = name;
                        else if (key == "last") v = in.last;
                        else if (key == "first") v = in.first;
                        else if (key == "id") v = in.id;
                        else if (key == "n") v = pad(index + 1, 2);
                        else if (key == "date") v = in.date;
                        else if (key == "folder") v = in.folder;
                        else known = false;
                        if (known) { out += v; i = e; continue; }
                    }
                }
                out += p[i];
            }
            // a block that was empty (no student known ...) leaves no doubled separators behind
            for (const char* d : { "__", "--", "  " })
                for (size_t k; (k = out.find(d)) != std::string::npos;) out.erase(k, 1);
            while (!out.empty() && (out.front() == '_' || out.front() == '-' || out.front() == ' ')) out.erase(out.begin());
            while (!out.empty() && (out.back() == '_' || out.back() == '-' || out.back() == ' ')) out.pop_back();
            return out;
        }
    }
    return name;
}

std::string applyRules(const std::vector<RenameRule>& rules, const RenameInput& in, int index) {
    std::string name = in.name;
    for (const auto& r : rules)
        if (r.enabled) name = applyOne(r, name, in, index);
    return safeFileName(name);
}

std::vector<RenamePlan> planRenames(const std::vector<RenameRule>& rules, const std::vector<RenameInput>& in, const std::vector<std::string>& taken,
                                    const std::vector<int>& index) {
    std::vector<RenamePlan> out(in.size());
    std::set<std::string> used(taken.begin(), taken.end());
    for (size_t i = 0; i < in.size(); ++i) {
        auto& p = out[i];
        p.from = in[i].name + in[i].ext;
        std::string base = applyRules(rules, in[i], i < index.size() ? index[i] : (int)i);
        if (base.empty()) { base = in[i].name; p.empty = true; }
        std::string to = base + in[i].ext;
        // the same name twice (in this folder): _2, _3 ...
        for (int k = 2; used.count(lower(to)); ++k) { to = base + "_" + std::to_string(k) + in[i].ext; p.collision = true; }
        used.insert(lower(to));
        p.to = to;
        p.changed = p.to != p.from;
    }
    return out;
}

std::string describe(const RenameRule& r) {
    auto q = [](const std::string& s) { return "\"" + s + "\""; };
    switch (r.type) {
        case RenameRule::Type::TrimStart: return trf("Cut {1} at the front", r.count);
        case RenameRule::Type::TrimEnd: return trf("Cut {1} at the end", r.count);
        case RenameRule::Type::RemoveMoodle: return tr("Remove Moodle's name and ID");
        case RenameRule::Type::Replace: return trf("Replace {1} with {2}", q(r.text), q(r.with));
        case RenameRule::Type::Prefix: return trf("Add {1} at the front", q(r.text));
        case RenameRule::Type::Suffix: return trf("Add {1} at the end", q(r.text));
        case RenameRule::Type::Number: return trf(r.atEnd ? "Number from {1} at the end" : "Number from {1} at the front", pad(r.count, r.digits));
        case RenameRule::Type::Schema: return trf("Name as {1}", r.text);
    }
    return {};
}

} // namespace mark
