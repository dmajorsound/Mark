#include "Moodle.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace mark {

static std::string lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }

MoodleName parseMoodlePath(const std::vector<std::string>& parts) {
    MoodleName m;
    // the part closest to the file wins (a folder inside an unpacked download, or the file itself)
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        const std::string& s = *it;
        size_t pos = s.find("_assignsubmission_");
        if (pos == std::string::npos) pos = s.find("_assignfeedback_");
        if (pos == std::string::npos) continue;
        // "<name>_<digits>" before it
        if (pos == 0) continue;
        const size_t us = s.rfind('_', pos - 1);
        if (us == std::string::npos || us == 0) continue;
        const std::string digits = s.substr(us + 1, pos - us - 1);
        if (digits.empty() || !std::all_of(digits.begin(), digits.end(), [](char c) { return std::isdigit((unsigned char)c); })) continue;
        // the prefix runs to the "_" after the plugin name ("file_", "onlinetext_")
        const size_t kind = s.find('_', pos + 1);                 // after "_assignsubmission"
        const size_t end = kind == std::string::npos ? std::string::npos : s.find('_', kind + 1);
        m.ok = true;
        m.fullName = s.substr(0, us);
        m.id = digits;
        m.prefix = end == std::string::npos ? s : s.substr(0, end + 1);
        return m;
    }
    return m;
}

void splitName(const std::string& fullName, std::string& first, std::string& last, bool lastNameFirst) {
    std::string n = fullName;
    while (!n.empty() && n.back() == ' ') n.pop_back();
    while (!n.empty() && n.front() == ' ') n.erase(n.begin());
    if (lastNameFirst) {   // "Huber Lena", "Huber Anna Maria"
        const size_t sp = n.find(' ');
        if (sp == std::string::npos) { first.clear(); last = n; return; }
        last = n.substr(0, sp);
        first = n.substr(sp + 1);
        return;
    }
    const size_t sp = n.rfind(' ');
    if (sp == std::string::npos) { first.clear(); last = n; return; }
    first = n.substr(0, sp);
    last = n.substr(sp + 1);
}

int nameOrderVote(const std::string& fullName, const std::string& fileName) {
    // plain ASCII lower case; other bytes (umlauts) stay as they are, which is enough to compare two spellings
    auto lower = [](std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); return s; };
    const std::string n = lower(fullName), f = lower(fileName);
    const size_t a = n.find_first_not_of(' '), z = n.find_last_not_of(' ');
    if (a == std::string::npos) return 0;
    const std::string name = n.substr(a, z - a + 1);
    const size_t sp1 = name.find(' '), sp2 = name.rfind(' ');
    if (sp1 == std::string::npos) return 0;
    const std::string firstWord = name.substr(0, sp1), lastWord = name.substr(sp2 + 1);
    if (firstWord == lastWord) return 0;
    // the file's first word: up to the first _ - . or space
    const std::string head = f.substr(0, f.find_first_of("_-. "));
    if (head.size() < 2) return 0;
    if (head == firstWord) return 1;
    if (head == lastWord) return -1;
    return 0;
}

std::vector<std::vector<std::string>> parseCsv(const std::string& textIn) {
    std::vector<std::vector<std::string>> rows;
    std::string text = textIn;
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) text = text.substr(3);
    // Moodle writes commas; a sheet saved by Excel in German uses semicolons
    size_t firstLine = text.find('\n');
    const std::string head = text.substr(0, firstLine);
    const char sep = std::count(head.begin(), head.end(), ';') > std::count(head.begin(), head.end(), ',') ? ';' : ',';
    std::vector<std::string> row;
    std::string f;
    bool q = false, any = false;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (q) {
            if (c == '"') { if (i + 1 < text.size() && text[i + 1] == '"') { f += '"'; ++i; } else q = false; }
            else f += c;
        } else if (c == '"') { q = true; any = true; }
        else if (c == sep) { row.push_back(f); f.clear(); any = true; }
        else if (c == '\r') {}
        else if (c == '\n') { row.push_back(f); f.clear(); if (any || row.size() > 1 || !row[0].empty()) rows.push_back(row); row.clear(); any = false; }
        else { f += c; any = true; }
    }
    if (any || !f.empty()) { row.push_back(f); rows.push_back(row); }
    return rows;
}

std::string writeCsv(const std::vector<std::vector<std::string>>& rows) {
    std::string o;
    for (const auto& r : rows) {
        for (size_t i = 0; i < r.size(); ++i) {
            if (i) o += ',';
            o += '"';
            for (char c : r[i]) { if (c == '"') o += "\"\""; else o += c; }
            o += '"';
        }
        o += '\n';
    }
    return o;
}

std::string Worksheet::idOf(const std::string& identifier) {
    std::string d;
    for (auto it = identifier.rbegin(); it != identifier.rend() && std::isdigit((unsigned char)*it); ++it) d.insert(d.begin(), *it);
    return d;
}

bool Worksheet::load(const std::string& text) {
    bom = text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF;
    rows = parseCsv(text);
    if (rows.size() < 1) return false;
    const auto& h = rows[0];
    auto find = [&](std::initializer_list<const char*> names, bool exact) {
        for (size_t i = 0; i < h.size(); ++i) {
            const std::string l = lower(h[i]);
            for (const char* n : names) if (exact ? l == lower(n) : l.find(lower(n)) != std::string::npos) return (int)i;
        }
        return -1;
    };
    // English and German Moodle
    colId = find({ "identifier", "id" }, true);
    colName = find({ "full name", "vollständiger name" }, true);
    colEmail = find({ "email address", "e-mail-adresse" }, true);
    colStatus = find({ "status" }, true);
    colGrade = find({ "grade", "bewertung" }, true);
    colMax = find({ "maximum grade", "bestwertung" }, true);
    colFeedback = find({ "feedback comments", "feedback als kommentar" }, true);
    colModified = find({ "last modified (submission)", "zuletzt geändert (abgabe)" }, true);
    if (colId < 0 && !h.empty() && idOf(rows.size() > 1 && !rows[1].empty() ? rows[1][0] : "").size() > 0) colId = 0;
    if (colGrade < 0) colGrade = find({ "grade", "bewertung" }, false);
    if (colFeedback < 0) colFeedback = find({ "feedback" }, false);
    return colId >= 0 && colGrade >= 0;
}

int Worksheet::rowFor(const std::string& id) const {
    if (colId < 0 || id.empty()) return -1;
    for (size_t r = 1; r < rows.size(); ++r)
        if ((int)rows[r].size() > colId && idOf(rows[r][(size_t)colId]) == id) return (int)r;
    return -1;
}

std::string Worksheet::field(int row, int col) const {
    if (row < 0 || col < 0 || row >= (int)rows.size() || col >= (int)rows[(size_t)row].size()) return {};
    return rows[(size_t)row][(size_t)col];
}

void Worksheet::set(int row, int col, const std::string& value) {
    if (row < 0 || col < 0 || row >= (int)rows.size()) return;
    auto& r = rows[(size_t)row];
    if ((int)r.size() <= col) r.resize((size_t)col + 1);
    r[(size_t)col] = value;
}

std::string Worksheet::text() const { return (bom ? std::string("\xEF\xBB\xBF") : std::string()) + writeCsv(rows); }

double Worksheet::maxGrade() const {
    if (colMax < 0) return 0;
    for (size_t r = 1; r < rows.size(); ++r) {
        std::string s = field((int)r, colMax);
        std::replace(s.begin(), s.end(), ',', '.');
        const double v = std::atof(s.c_str());
        if (v > 0) return v;
    }
    return 0;
}

} // namespace mark
