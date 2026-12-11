#include "Scene.h"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace mark {

// the things MARK listens for, each with the words picture and sound recognisers use for it
// (Vision and SoundAnalysis on the Mac name things in English, with "_" between words)
static const std::map<std::string, std::string>& groups() {
    static const std::map<std::string, std::string> g = [] {
        const std::vector<std::pair<const char*, std::vector<const char*>>> list = {
            { "dog",        { "dog", "canine", "puppy", "bark", "howl", "growl", "whimper" } },
            { "cat",        { "cat", "feline", "kitten", "meow", "purr", "hiss" } },
            { "bird",       { "bird", "birds", "chirp", "tweet", "songbird", "crow", "caw", "pigeon", "dove", "coo", "owl", "hoot", "duck", "quack", "goose", "rooster", "crowing", "chicken", "cluck", "gull", "seagull" } },
            { "horse",      { "horse", "pony", "neigh", "whinny", "gallop", "hoof" } },
            { "cow",        { "cow", "cattle", "moo", "bull" } },
            { "sheep",      { "sheep", "lamb", "bleat", "goat" } },
            { "insect",     { "insect", "bee", "wasp", "fly", "mosquito", "buzz", "cricket", "crickets" } },
            { "car",        { "car", "automobile", "vehicle", "sedan", "truck", "van", "engine", "tire", "tires", "skid", "squeal", "honk", "horn" } },
            { "motorcycle", { "motorcycle", "motorbike", "scooter", "moped" } },
            { "bicycle",    { "bicycle", "bike", "cycling" } },
            { "train",      { "train", "railway", "railroad", "locomotive", "tram", "subway" } },
            { "aircraft",   { "airplane", "aeroplane", "aircraft", "jet", "plane", "propeller" } },
            { "helicopter", { "helicopter" } },
            { "boat",       { "boat", "ship", "sailboat", "motorboat", "ferry" } },
            { "door",       { "door", "doorway", "knock", "slam", "doorbell" } },
            { "glass",      { "glass", "glassware", "wineglass", "clink", "shatter", "chink" } },
            { "water",      { "water", "river", "stream", "waterfall", "ocean", "sea", "wave", "waves", "lake", "rain", "splash", "pour", "drip", "faucet" } },
            { "fire",       { "fire", "flame", "fireplace", "campfire", "bonfire", "crackle" } },
            { "explosion",  { "explosion", "fireworks", "firework", "blast", "boom" } },
            { "gun",        { "gun", "firearm", "rifle", "pistol", "gunshot", "gunfire" } },
            { "clock",      { "clock", "tick", "tock" } },
            { "phone",      { "phone", "telephone", "smartphone", "ringtone" } },
            { "bell",       { "bell", "bells" } },
            { "keyboard",   { "keyboard", "typing", "typewriter" } },
            { "baby",       { "baby", "infant", "crying", "babble" } },
            { "guitar",     { "guitar" } },
            { "piano",      { "piano" } },
            { "drum",       { "drum", "drums", "drumkit" } },
            { "violin",     { "violin", "fiddle", "cello" } },
            { "trumpet",    { "trumpet", "brass", "trombone", "saxophone" } },
            { "applause",   { "audience", "crowd", "applause", "clapping", "cheering" } },
            { "footsteps",  { "footsteps", "walk", "walking", "running" } },
        };
        std::map<std::string, std::string> m;
        for (auto& [group, words] : list) for (const char* w : words) m.emplace(w, group);   // the first group wins
        return m;
    }();
    return g;
}

// the words of a recogniser's label: "dog_bark" -> dog, bark; "Glass, Wine" -> glass, wine
static std::vector<std::string> words(const std::string& label) {
    std::vector<std::string> out; std::string w;
    for (char c : label) {
        if (std::isalpha((unsigned char)c)) w += (char)std::tolower((unsigned char)c);
        else if (!w.empty()) { out.push_back(w); w.clear(); }
    }
    if (!w.empty()) out.push_back(w);
    return out;
}

std::string soundGroup(const std::string& label) {
    for (const auto& w : words(label)) {
        auto f = groups().find(w);
        if (f != groups().end()) return f->second;
    }
    return {};
}

std::vector<SceneHint> sceneHints(const std::vector<SceneFrame>& picture, const std::vector<SoundWindow>& sound, double pictureAt,
                                  float minPicture, float minSound, double minSeconds) {
    std::vector<SceneHint> out;
    if (picture.size() < 2) return out;
    // the step between two picture samples (for the length of a run and the gap it may have)
    std::vector<double> steps;
    for (size_t i = 1; i < picture.size(); ++i) steps.push_back(picture[i].time - picture[i - 1].time);
    std::nth_element(steps.begin(), steps.begin() + (long)steps.size() / 2, steps.end());
    const double step = std::max(0.04, steps[steps.size() / 2]);

    // runs: one group seen in neighbouring samples (one missing sample is allowed)
    struct Run { double start, end; std::string label; float best; };
    std::map<std::string, Run> open;
    std::vector<std::pair<std::string, Run>> runs;
    for (const auto& f : picture) {
        std::map<std::string, std::pair<std::string, float>> seen;   // group -> its best label in this frame
        for (const auto& l : f.labels) {
            if (l.confidence < minPicture) continue;
            const std::string g = soundGroup(l.id);
            if (g.empty()) continue;
            auto& s = seen[g];
            if (l.confidence > s.second) s = { l.id, l.confidence };
        }
        for (auto it = open.begin(); it != open.end();) {   // close the runs not seen for more than one step
            if (!seen.count(it->first) && f.time - it->second.end > 2.0 * step + 1e-6) { runs.push_back(*it); it = open.erase(it); }
            else ++it;
        }
        for (auto& [g, l] : seen) {
            auto it = open.find(g);
            if (it == open.end()) open[g] = { f.time, f.time + step, l.first, l.second };
            else { it->second.end = f.time + step; if (l.second > it->second.best) { it->second.best = l.second; it->second.label = l.first; } }
        }
    }
    for (auto& r : open) runs.push_back(r);
    std::sort(runs.begin(), runs.end(), [](const auto& a, const auto& b) { return a.second.start < b.second.start; });

    // each run long enough: is a fitting sound heard while it is seen (one second before and after counts too)?
    for (const auto& [g, r] : runs) {
        if (r.end - r.start < minSeconds - 1e-6) continue;
        const double from = r.start + pictureAt - 1.0, to = r.end + pictureAt + 1.0;
        bool heard = false;
        for (const auto& w : sound) {
            if (w.end < from || w.start > to) continue;
            for (const auto& l : w.labels) if (l.confidence >= minSound && soundGroup(l.id) == g) { heard = true; break; }
            if (heard) break;
        }
        if (!heard && out.size() < 10) out.push_back({ r.start + pictureAt, r.end + pictureAt, g, r.label });
    }
    return out;
}

} // namespace mark
