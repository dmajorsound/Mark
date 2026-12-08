#include "Rpp.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>

namespace mark {

double RppProject::end() const {
    double e = 0.0;
    for (const auto& t : tracks) for (const auto& i : t.items) e = std::max(e, i.position + i.length);
    return e;
}
int RppProject::itemCount() const { int n = 0; for (const auto& t : tracks) n += (int)t.items.size(); return n; }

// one line of an .rpp as tokens: REAPER quotes with " ' or ` when a value has spaces
static std::vector<std::string> tokens(const std::string& line) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
        if (i >= line.size()) break;
        const char q = line[i];
        if (q == '"' || q == '\'' || q == '`') {
            const size_t e = line.find(q, i + 1);
            out.push_back(line.substr(i + 1, (e == std::string::npos ? line.size() : e) - i - 1));
            i = e == std::string::npos ? line.size() : e + 1;
        } else {
            size_t e = i;
            while (e < line.size() && line[e] != ' ' && line[e] != '\t' && line[e] != '\r') ++e;
            out.push_back(line.substr(i, e - i));
            i = e;
        }
    }
    return out;
}

static double num(const std::vector<std::string>& t, size_t i, double d = 0.0) { return i < t.size() ? std::atof(t[i].c_str()) : d; }

static std::string fileNameOf(const std::string& path) {
    const size_t s = path.find_last_of("/\\");
    return s == std::string::npos ? path : path.substr(s + 1);
}

bool parseRpp(const std::string& text, RppProject& out, std::string& error) {
    out = RppProject();
    std::istringstream in(text);
    std::string line;
    std::vector<std::string> stack;           // the open blocks (REAPER_PROJECT, TRACK, ITEM, SOURCE ...)
    bool isProject = false;
    int depth = 0, nextDepth = 0;
    int renderMode = 1;
    double renderCustomStart = 0.0, selStart = 0.0, selEnd = 0.0;
    std::map<int, size_t> openRegions;        // region index -> its entry in markers (waiting for the end line)
    RppItem item; bool takeSelected = false, haveName = false; std::string sourceName;

    while (std::getline(in, line)) {
        const auto t = tokens(line);
        if (t.empty()) continue;
        const std::string& k = t[0];
        if (k[0] == '<') {
            const std::string tag = k.substr(1);
            if (stack.empty()) {
                if (tag != "REAPER_PROJECT") { error = "not a REAPER project"; return false; }   // i18n: no
                isProject = true;
            }
            if (tag == "TRACK" && stack.size() == 1) { out.tracks.push_back({}); depth = nextDepth; out.tracks.back().depth = depth; }
            if (tag == "ITEM" && !out.tracks.empty()) { item = RppItem(); takeSelected = false; haveName = false; sourceName.clear(); }
            stack.push_back(tag);
            continue;
        }
        if (k == ">") {
            if (stack.empty()) continue;
            if (stack.back() == "ITEM" && !out.tracks.empty()) {
                if (!haveName) item.name = sourceName;
                out.tracks.back().items.push_back(item);
            }
            stack.pop_back();
            continue;
        }
        if (stack.empty()) continue;
        const std::string& in_ = stack.back();
        if (in_ == "REAPER_PROJECT") {   // i18n: no
            if (k == "RENDER_RANGE") { renderMode = (int)num(t, 1, 1); renderCustomStart = num(t, 2); }   // i18n: no
            else if (k == "SELECTION") { selStart = num(t, 1); selEnd = num(t, 2); }
            else if (k == "PROJOFFS") out.projectTcOffset = num(t, 1);
            else if (k == "MARKER" && t.size() >= 3) {
                const int idx = (int)num(t, 1);
                const double pos = num(t, 2);
                const std::string name = t.size() > 3 ? t[3] : std::string();
                const int flags = (int)num(t, 4);
                auto open = openRegions.find(idx);
                if (open != openRegions.end() && (flags & 1)) {   // the second line of a region: its end
                    out.markers[open->second].end = pos;
                    openRegions.erase(open);
                } else {
                    out.markers.push_back({ pos, -1.0, name });
                    if (flags & 1) openRegions[idx] = out.markers.size() - 1;
                }
            }
        } else if (in_ == "TRACK" && !out.tracks.empty()) {
            if (k == "NAME") out.tracks.back().name = t.size() > 1 ? t[1] : std::string();
            else if (k == "ISBUS") {   // 1 n: a folder starts here; 2 -n: this track closes n folders
                const int a = (int)num(t, 1), b = (int)num(t, 2);
                if (a == 1) nextDepth = depth + 1;
                else if (a == 2) nextDepth = std::max(0, depth + b);
                else nextDepth = depth;
            }
        } else if (in_ == "ITEM") {
            if (k == "POSITION") item.position = num(t, 1);
            else if (k == "LENGTH") item.length = num(t, 1);
            else if (k == "MUTE") item.muted = num(t, 1) != 0.0;
            else if (k == "TAKE") { takeSelected = t.size() > 1 && t[1] == "SEL"; if (takeSelected) haveName = false; }
            else if (k == "NAME" && (!haveName || takeSelected)) { item.name = t.size() > 1 ? t[1] : std::string(); haveName = true; takeSelected = false; }
        } else if (in_ == "SOURCE") {
            if (k == "FILE" && sourceName.empty() && t.size() > 1) sourceName = fileNameOf(t[1]);
        }
    }
    if (!isProject) { error = "not a REAPER project"; return false; }   // i18n: no
    // where the render starts: the render bounds of the project
    switch (renderMode) {
        case 0: out.renderStart = renderCustomStart; out.renderSource = "custom range"; break;   // i18n: no
        case 2: out.renderStart = selEnd > selStart ? selStart : 0.0; out.renderSource = "time selection"; break;   // i18n: no
        case 3: case 5: {
            double first = -1.0;
            for (auto& m : out.markers) if (m.end >= 0 && (first < 0 || m.position < first)) first = m.position;
            out.renderStart = std::max(0.0, first); out.renderSource = "regions"; break;   // i18n: no
        }
        default: out.renderStart = 0.0; out.renderSource = "entire project"; break;   // i18n: no
    }
    return true;
}

} // namespace mark
