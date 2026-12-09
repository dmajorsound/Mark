#include "Rpp.h"
#include <algorithm>
#include <cctype>
#include <cmath>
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

static std::string lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }

int RppProject::regionForFile(const std::string& fileName) const {
    // the longest region name found in the file name ("Ex3_Scene 2.wav" -> region "Scene 2"); spaces may be _ or -
    auto norm = [](std::string s) { s = lower(s); for (auto& c : s) if (c == ' ' || c == '-' || c == '.') c = '_'; return s; };
    const std::string f = norm(fileName);
    int best = -1; size_t bestLen = 0;
    for (size_t i = 0; i < markers.size(); ++i) {
        if (markers[i].end < 0 || markers[i].name.empty()) continue;
        const std::string r = norm(markers[i].name);
        if (r.size() > bestLen && f.find(r) != std::string::npos) { best = (int)i; bestLen = r.size(); }
    }
    return best;
}

int64_t rppColourToRgb(uint32_t c) {
    if (!(c & 0x1000000)) return -1;
    // stored like Windows' RGB(): 0x00BBGGRR
    const uint32_t r = c & 0xff, g = (c >> 8) & 0xff, b = (c >> 16) & 0xff;
    return (int64_t)((r << 16) | (g << 8) | b);
}

double rppFadeGain(const RppFade& f, double x) {
    x = std::clamp(x, 0.0, 1.0);
    switch (f.shape) {
        case 1: return std::sqrt(x);                                   // fast start (equal power like)
        case 2: return x * x;                                          // fast end
        case 3: return std::pow(x, 0.25);                              // fast start, steep
        case 4: return std::pow(x, 4.0);                               // fast end, steep
        case 5: return 0.5 - 0.5 * std::cos(x * 3.14159265358979);     // slow start and end
        case 6: { const double s = 0.5 - 0.5 * std::cos(x * 3.14159265358979); return s * s * (3 - 2 * s); }   // steeper S
        default: break;
    }
    // 0: linear, bent by the curve (-1 .. 1)
    if (std::abs(f.curve) > 1e-6) return std::pow(x, std::pow(4.0, -f.curve));
    return x;
}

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

// "VST: ReaEQ (Cockos)" -> "ReaEQ (Cockos)"; JS: the script's path
static std::string fxName(const std::string& tag, const std::vector<std::string>& t) {
    std::string n = t.size() > 1 ? t[1] : tag;
    const size_t c = n.find(": ");
    if (c != std::string::npos && c < 8) n = n.substr(c + 2);
    return n;
}

namespace {
struct Take {
    std::string name, file;
    double vol = 1.0, soffs = 0.0, rate = 1.0;
    int chanMode = 0;
    bool sel = false;
    std::vector<std::string> fx;
    RppEnvelope volEnv, panEnv;
};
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
    RppItem item; std::vector<Take> takes; double itemVol = 1.0;
    RppEnvelope* env = nullptr;               // the envelope block being read
    bool nextFxBypassed = false;

    auto inBlock = [&](const char* tag) { return std::find(stack.begin(), stack.end(), tag) != stack.end(); };
    auto isEnv = [](const std::string& s) { return s == "VOLENV2" || s == "PANENV2" || s == "VOLENV" || s == "PANENV" || s == "VOLENV3"; };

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
            const std::string parent = stack.empty() ? std::string() : stack.back();
            if (tag == "TRACK" && stack.size() == 1) { out.tracks.push_back({}); depth = nextDepth; out.tracks.back().depth = depth; }
            else if (tag == "ITEM" && !out.tracks.empty()) { item = RppItem(); takes.assign(1, Take()); itemVol = 1.0; }
            else if (parent == "TRACK" && (tag == "VOLENV2" || tag == "PANENV2") && !out.tracks.empty()) {
                env = tag == "VOLENV2" ? &out.tracks.back().volEnv : &out.tracks.back().panEnv;
                *env = RppEnvelope();   // the main envelope replaces a pre-FX / trim one read before it
            }
            // the pre-FX volume / pan (VOLENV / PANENV) and the trim (VOLENV3): used when the track has no
            // VOLENV2 / PANENV2 points (they come after it in the file, so they fill only an empty envelope)
            else if (parent == "TRACK" && (tag == "VOLENV" || tag == "VOLENV3" || tag == "PANENV") && !out.tracks.empty()) {
                auto& target = tag == "PANENV" ? out.tracks.back().panEnv : out.tracks.back().volEnv;
                if (target.points.empty()) { target = RppEnvelope(); env = &target; }
            }
            else if (parent == "ITEM" && (tag == "VOLENV" || tag == "PANENV") && !takes.empty())
                env = tag == "VOLENV" ? &takes.back().volEnv : &takes.back().panEnv;
            else if (parent == "FXCHAIN" && !out.tracks.empty() && !inBlock("ITEM")) {   // a track FX
                out.tracks.back().fx.push_back(fxName(tag, t));
                out.tracks.back().fxBypassed.push_back(nextFxBypassed);
                nextFxBypassed = false;
            } else if (parent == "TAKEFX" && !takes.empty()) { takes.back().fx.push_back(fxName(tag, t)); nextFxBypassed = false; }
            stack.push_back(tag);
            continue;
        }
        if (k == ">") {
            if (stack.empty()) continue;
            const std::string tag = stack.back();
            if (tag == "ITEM" && !out.tracks.empty()) {
                // the active take: the one marked SEL, else the first
                size_t a = 0;
                for (size_t i = 0; i < takes.size(); ++i) if (takes[i].sel) a = i;
                const Take& tk = takes[a];
                item.name = tk.name.empty() ? fileNameOf(tk.file) : tk.name;
                item.sourceFile = tk.file;
                item.sourceOffset = tk.soffs; item.playRate = tk.rate > 0 ? tk.rate : 1.0;
                item.chanMode = tk.chanMode;
                item.gain = itemVol * tk.vol;
                item.takeFx = tk.fx;
                item.volEnv = tk.volEnv; item.panEnv = tk.panEnv;
                out.tracks.back().items.push_back(item);
            }
            if (isEnv(tag)) env = nullptr;
            stack.pop_back();
            continue;
        }
        if (stack.empty()) continue;
        const std::string& in_ = stack.back();
        if (env && isEnv(in_)) {
            if (k == "ACT") env->active = num(t, 1) != 0.0;
            else if (k == "VIS") env->visible = num(t, 1) != 0.0;
            else if (k == "PT") env->points.push_back({ num(t, 1), num(t, 2), (int)num(t, 3) });
            continue;
        }
        if (in_ == "REAPER_PROJECT") {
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
            auto& tr = out.tracks.back();
            if (k == "NAME") tr.name = t.size() > 1 ? t[1] : std::string();
            else if (k == "PEAKCOL") tr.colour = (uint32_t)std::strtoul(t.size() > 1 ? t[1].c_str() : "0", nullptr, 10);
            else if (k == "MUTESOLO") { tr.muted = num(t, 1) != 0.0; tr.soloed = num(t, 2) != 0.0; }
            else if (k == "VOLPAN") { tr.volume = num(t, 1, 1.0); tr.pan = num(t, 2); }
            else if (k == "TRACKHEIGHT") tr.height = std::max(0, (int)num(t, 1));
            else if (k == "BUSCOMP") tr.folderCollapsed = (int)num(t, 2) == 2;   // the arrange view: 0 normal, 1 small, 2 collapsed
            else if (k == "SHOWINMIX") { if (t.size() > 4 && num(t, 4, 1.0) == 0.0) tr.hidden = true; }   // the 4th value: shown in the arrange view
            else if (k == "ISBUS") {   // 1 n: a folder starts here; 2 -n: this track closes n folders
                const int a = (int)num(t, 1), b = (int)num(t, 2);
                if (a == 1) { nextDepth = depth + 1; tr.folder = true; }
                else if (a == 2) nextDepth = std::max(0, depth + b);
                else nextDepth = depth;
            }
        } else if (in_ == "FXCHAIN" || in_ == "TAKEFX") {
            if (k == "BYPASS") nextFxBypassed = num(t, 1) != 0.0;
        } else if (in_ == "ITEM") {
            Take& tk = takes.back();
            if (k == "POSITION") item.position = num(t, 1);
            else if (k == "LENGTH") item.length = num(t, 1);
            else if (k == "MUTE") item.muted = num(t, 1) != 0.0;
            else if (k == "COLOR") item.colour = (uint32_t)std::strtoul(t.size() > 1 ? t[1].c_str() : "0", nullptr, 10);
            else if (k == "FADEIN" || k == "FADEOUT") {
                // shape, length, auto (crossfade) length that wins when set, ..., curve
                RppFade f;
                f.shape = (int)num(t, 1);
                f.length = num(t, 3) > 0.0 ? num(t, 3) : num(t, 2);
                f.curve = num(t, 6);
                (k == "FADEIN" ? item.fadeIn : item.fadeOut) = f;
            }
            else if (k == "TAKE") { takes.push_back(Take()); takes.back().sel = t.size() > 1 && t[1] == "SEL"; }
            else if (k == "NAME") tk.name = t.size() > 1 ? t[1] : std::string();
            else if (k == "SOFFS") tk.soffs = num(t, 1);
            else if (k == "PLAYRATE") tk.rate = num(t, 1, 1.0);
            else if (k == "CHANMODE") tk.chanMode = (int)num(t, 1);
            else if (k == "VOLPAN") {
                // the first take's line also carries the item's volume: item vol, pan, take vol
                if (takes.size() == 1) { itemVol = num(t, 1, 1.0); tk.vol = num(t, 3, 1.0); }
                else tk.vol = num(t, 1, 1.0);
            }
        } else if (in_ == "SOURCE" && !takes.empty()) {
            if (k == "FILE" && takes.back().file.empty() && t.size() > 1) takes.back().file = t[1];
        }
    }
    if (!isProject) { error = "not a REAPER project"; return false; }   // i18n: no
    // the children of a collapsed folder are not shown in the arrange view
    for (size_t i = 0, hideBelow = SIZE_MAX; i < out.tracks.size(); ++i) {
        auto& tr = out.tracks[i];
        if (hideBelow != SIZE_MAX && (size_t)tr.depth > hideBelow) { tr.hidden = true; continue; }
        hideBelow = tr.folder && tr.folderCollapsed ? (size_t)tr.depth : SIZE_MAX;
    }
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
    out.rendersRegions = renderMode == 3 || renderMode == 5;
    return true;
}

std::vector<RppRenderNote> rppRenderNotes(const RppProject& p, double renderStart, double renderLength) {
    std::vector<RppRenderNote> out;
    const double end = renderStart + renderLength;
    bool anySolo = false;
    for (const auto& t : p.tracks) anySolo = anySolo || t.soloed;
    for (const auto& t : p.tracks) {
        if (anySolo && t.soloed) out.push_back({ "solo", t.name, {}, 0.0 });   // i18n: no
        for (const auto& it : t.items) {
            if (it.length <= 0) continue;
            if (t.muted || it.muted) { out.push_back({ "muted", t.name, it.name, it.position }); continue; }   // i18n: no
            if (anySolo && !t.soloed) continue;   // not rendered because of the solo: the solo note says it
            if (it.position >= end - 0.01) out.push_back({ "after", t.name, it.name, it.position });   // i18n: no
            else if (it.position + it.length <= renderStart + 0.01) out.push_back({ "before", t.name, it.name, it.position });   // i18n: no
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const RppRenderNote& a, const RppRenderNote& b) { return a.position < b.position; });
    return out;
}

} // namespace mark
