#include "History.h"

namespace mark {

static juce::File historyFile() { return appDataFolder().getChildFile("history.json"); }

juce::String historyKey(const Item& it) {
    if (!it.moodle.ok || it.lastName.empty()) return {};
    return (juce::String::fromUTF8(it.lastName.c_str()) + " " + juce::String::fromUTF8(it.firstName.c_str())).trim().toLowerCase();
}

static juce::var readAll() {
    const juce::var v = juce::JSON::parse(historyFile());
    return v.isObject() ? v : juce::var(new juce::DynamicObject());
}

std::vector<HistoryEntry> historyOf(const Item& it, const juce::String& currentExercise) {
    std::vector<HistoryEntry> out;
    const juce::String key = historyKey(it);
    if (key.isEmpty()) return out;
    const juce::var all = readAll();
    if (auto* a = all[juce::Identifier(key)].getArray()) {
        for (int i = a->size() - 1; i >= 0; --i) {   // newest last in the file
            const juce::var& e = (*a)[i];
            HistoryEntry h;
            h.exercise = e["exercise"].toString();
            if (h.exercise == currentExercise) continue;
            h.date = e["date"].toString(); h.qc = e["qc"].toString(); h.result = e["result"].toString();
            h.percent = e.hasProperty("percent") ? (double)e["percent"] : -1.0; h.correction = (bool)e["correction"];
            if (auto* is = e["issues"].getArray()) for (auto& s : *is) h.issues.add(s.toString());
            out.push_back(h);
        }
    }
    return out;
}

std::vector<HistoryEntry> fullHistoryOf(const Item& it) {
    auto v = historyOf(it, {});
    std::reverse(v.begin(), v.end());
    return v;
}

void recordHistory(const Item& it, const HistoryEntry& h) {
    const juce::String key = historyKey(it);
    if (key.isEmpty() || h.exercise.isEmpty()) return;
    juce::var all = readAll();
    juce::Array<juce::var> list;
    if (auto* a = all[juce::Identifier(key)].getArray()) for (auto& e : *a) if (e["exercise"].toString() != h.exercise) list.add(e);
    auto* o = new juce::DynamicObject();
    o->setProperty("exercise", h.exercise); o->setProperty("date", h.date); o->setProperty("qc", h.qc); o->setProperty("result", h.result);
    o->setProperty("percent", h.percent); o->setProperty("correction", h.correction);
    juce::Array<juce::var> is; for (auto& s : h.issues) is.add(s);
    o->setProperty("issues", is);
    list.add(juce::var(o));
    while (list.size() > 30) list.remove(0);
    if (auto* d = all.getDynamicObject()) d->setProperty(juce::Identifier(key), list);
    historyFile().getParentDirectory().createDirectory();
    historyFile().replaceWithText(juce::JSON::toString(all));
}

static juce::File namesFile() { return appDataFolder().getChildFile("names.json"); }

juce::String greetingName(const Item& it) {
    if (!it.callName.empty()) return juce::String::fromUTF8(it.callName.c_str());
    if (!it.moodle.ok || it.firstName.empty()) return {};
    if (const juce::String key = historyKey(it); key.isNotEmpty()) {
        const juce::var v = juce::JSON::parse(namesFile());
        if (v.hasProperty(juce::Identifier(key)) && v[juce::Identifier(key)].toString().trim().isNotEmpty()) return v[juce::Identifier(key)].toString().trim();
    }
    return juce::String::fromUTF8(it.firstName.c_str());
}

void saveCallName(const Item& it, const juce::String& name) {
    const juce::String key = historyKey(it);
    if (key.isEmpty()) return;
    juce::var v = juce::JSON::parse(namesFile());
    if (!v.isObject()) v = juce::var(new juce::DynamicObject());
    if (auto* d = v.getDynamicObject()) {
        if (name.trim().isEmpty()) d->removeProperty(juce::Identifier(key));
        else d->setProperty(juce::Identifier(key), name.trim());
    }
    namesFile().getParentDirectory().createDirectory();
    namesFile().replaceWithText(juce::JSON::toString(v));
}

} // namespace mark
