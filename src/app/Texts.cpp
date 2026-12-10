#include "Texts.h"
#include "Library.h"   // appDataFolder()
#include "Theme.h"     // _u
#include <algorithm>
#include <map>

// text-check: every literal is read as UTF-8 (lines(), the help lambdas and checkName go through juce::String::fromUTF8)

namespace mark {

namespace {

// texts with umlauts: UTF-8 literals made into juce::Strings
juce::StringArray lines(std::initializer_list<const char*> xs) {
    juce::StringArray a;
    for (auto* x : xs) a.add(juce::String::fromUTF8(x));
    return a;
}

struct LangTexts {
    std::vector<PhraseGroup> phrases;
    std::map<juce::String, CheckHelp> help;
};

// ---- the built-in defaults (Bernd's wording can replace every line in Settings > Texts) ----
// Written for students: "du", short, and always with the REAPER step.

LangTexts defaultsDe() {
    LangTexts t;
    t.phrases = {
        { "Allgemein", lines({
            "Die Mischung ist sauber und gut verständlich.",
            "Bitte vor der Abgabe die Vorgaben (Format, Lautheit) noch einmal prüfen.",
            "Hör dir die markierten Stellen in Ruhe auf Kopfhörern an.",
        }) },
        { "Technik", lines({
            "Die Lautheit passt nicht zur Vorgabe: miss am Master mit einem LUFS-Meter.",
            "Achte auf den True Peak: Limiter als letztes Plugin, Ceiling -1 dBTP.",
            "Falsches Format: bitte als WAV mit 48 kHz und 24 bit rendern.",
        }) },
        { "Sounddesign", lines({
            "Die Atmo trägt die Szene und gibt dem Raum Tiefe.",
            "An einigen Schnitten reißt die Atmo ab: zieh sie unter dem Schnitt durch.",
            "Geräusche und Bild sind synchron, das wirkt glaubwürdig.",
            "Einige Geräusche sind zu laut gegenüber dem Dialog.",
        }) },
        { "Gesamteindruck", lines({
            "Musik, Dialog und Geräusche stehen gut zueinander, die Mischung erzählt die Geschichte.",
            "Der Dialog geht stellenweise unter: nimm die Musik dort etwas zurück.",
            "Mutige Ideen im Sounddesign, die zur Szene passen.",
        }) },
    };
    auto h = [&](const char* id, const char* why, const char* how) { t.help[id] = { juce::String::fromUTF8(why), juce::String::fromUTF8(how) }; };
    h("rate", "Film und TV arbeiten mit 48 kHz. Eine andere Abtastrate wird im Schnitt umgerechnet oder läuft falsch.",
              "File > Render: Sample rate 48000. Die Projekt-Abtastrate unter Project Settings prüfen.");
    h("bits", "24 bit geben genug Reserve. MP3 oder AAC verlieren Details, die die Mischung braucht.",
              "File > Render: Format WAV, WAV bit depth 24 bit PCM.");
    h("channels", "Das Kanalformat muss zur Vorgabe passen, sonst landet der Ton im Schnitt auf den falschen Spuren.",
                  "File > Render: Channels auf Stereo (oder 6 für 5.1); der Master braucht dieselbe Kanalzahl.");
    h("length", "Ton und Bild müssen gleich lang sein, sonst stimmt die Synchronität am Ende nicht.",
                "Die Time Selection genau auf die Bildlänge setzen und im Render-Dialog Bounds: Time selection wählen.");
    h("lufs", "Sender und Festivals verlangen eine feste Lautheit (EBU R128: -23 LUFS). Zu laut wird abgelehnt oder hart heruntergeregelt.",
              "Am Master mit einem Loudness-Meter messen (z. B. JS: Loudness Meter) und Master oder Gruppen anpassen, bis der integrierte Wert stimmt.");
    h("lra", "Die Loudness Range zeigt den Abstand zwischen leisen und lauten Stellen. Ist er zu groß, geht leiser Dialog unter.",
             "Leise Passagen anheben, laute zähmen: Volume-Automation und sanfte Kompression auf den Gruppen.");
    h("stmax", "Einzelne sehr laute Momente wirken im Kino und im TV unangenehm und können Vorgaben überschreiten.",
               "Die Stelle anhören und mit Volume-Automation oder einem Kompressor auf der Gruppe abfangen.");
    h("tp", "Über dem True-Peak-Limit verzerrt das Signal nach der Wandlung oder beim Codieren (Streaming, TV).",
            "Einen True-Peak-Limiter als letztes Plugin auf den Master, Ceiling auf -1 dBTP (oder die Vorgabe).");
    h("clip", "Clipping ist hörbare Verzerrung und lässt sich danach nicht mehr reparieren.",
              "Die markierten Stellen suchen und den Pegel der Spur oder Gruppe vor dem Limiter senken. Der Master bleibt unter 0 dBFS.");
    h("gaps", "Digitale Stille mitten im Film fällt sofort auf. Meist fehlt Atmo oder ein Schnitt ist offen.",
              "Die Stelle im Projekt suchen, Atmo durchziehen oder die Lücke schließen. Auf leere Items und Fades achten.");
    h("stereo", "Eine Mono-Mischung als Stereo (links gleich rechts) verschenkt Raum oder zeigt einen Fehler beim Rendern.",
                "Panorama und Stereo-Atmos prüfen; im Render-Dialog Stereo wählen, nicht Mono.");
    h("phase", "Gegenphasige Anteile verschwinden, wenn jemand in Mono hört (Handy, TV-Lautsprecher).",
               "Den Master kurz auf Mono schalten. Bei auffälligen Spuren die Polarität (Ø) und Stereo-Effekte prüfen.");
    h("layout", "Bei 5.1 muss die Kanalreihenfolge stimmen (L R C LFE Ls Rs), sonst kommt der Dialog aus dem falschen Lautsprecher.",
                "Master auf 6 Kanäle, den Surround-Panner benutzen und die Reihenfolge im Render-Dialog prüfen.");
    h("lfe", "Im LFE haben nur Tiefen unter 120 Hz etwas verloren. Alles darüber klingt falsch und fehlt im Downmix.",
             "Einen Tiefpass bei 120 Hz auf den LFE-Send oder -Kanal.");
    h("center", "Dialog gehört im 5.1 in den Center, damit ihn alle im Raum verstehen.",
                "Die Dialogspuren mit dem Surround-Panner in den Center legen.");
    h("surrounds", "Leere Surrounds heißen, dass die 5.1-Mischung den Raum nicht nutzt.",
                   "Atmo und Musik mit dem Surround-Panner auch nach hinten verteilen.");
    h("front", "Ein leerer Frontkanal deutet auf ein Routing-Problem hin.",
               "Routing und Panner der Gruppen prüfen und die Kanalzuordnung am Master kontrollieren.");
    h("downmix", "Viele hören den Film später als Stereo-Downmix. Wird der zu laut, verzerrt er dort.",
                 "Center und Surrounds etwas zurücknehmen oder einen Limiter auf den Master; den Downmix kurz probehören.");
    h("data", "Die Datei enthält codierte Daten (z. B. Dolby E) statt hörbarem Ton, so kann sie niemand abspielen.",
              "Ein normales PCM-WAV rendern, nicht den codierten Stream.");
    h("me", "Die M&E-Mischung (Music & Effects) ist für die Synchronfassung. Verständlicher Dialog darin stört die neue Sprache.",
            "Die markierten Stellen anhören, den Dialog stummschalten und fehlende Geräusche oder Atmo ersetzen.");
    h("music", "Springt der Beat an einem Schnitt, hört man den Schnitt. Ein Loop mit Versatz holpert bei jeder Wiederholung.",
               "Schnitte auf den Beat legen (Snap an das Grid in Takten), kurze Crossfades; den Loop-Punkt auf eine Taktgrenze setzen.");
    h("sense", "Unklare oder fehlerhafte Sätze lenken vom Film ab. (Ein Hinweis eines Sprachmodells: es kann sich irren.)",
               "Die Stelle anhören. Wenn der Satz wirklich nicht stimmt: einen anderen Take nehmen oder neu aufnehmen.");
    return t;
}

LangTexts defaultsEn() {
    LangTexts t;
    t.phrases = {
        { "General", lines({
            "The mix is clean and easy to follow.",
            "Please check the delivery specs (format, loudness) again before you hand in.",
            "Listen to the marked places calmly on headphones.",
        }) },
        { "Technical", lines({
            "The loudness does not meet the spec: measure on the master with a LUFS meter.",
            "Watch the true peak: a limiter as the last plugin, ceiling -1 dBTP.",
            "Wrong format: please render a WAV at 48 kHz and 24 bit.",
        }) },
        { "Sound design", lines({
            "The ambience carries the scene and gives the room depth.",
            "At some cuts the ambience breaks off: run it under the cut.",
            "Effects and picture are in sync, that feels believable.",
            "Some effects are too loud against the dialogue.",
        }) },
        { "Overall impression", lines({
            "Music, dialogue and effects sit well together, the mix tells the story.",
            "The dialogue gets lost in places: pull the music back there.",
            "Brave sound design ideas that fit the scene.",
        }) },
    };
    auto h = [&](const char* id, const char* why, const char* how) { t.help[id] = { juce::String::fromUTF8(why), juce::String::fromUTF8(how) }; };
    h("rate", "Film and TV work at 48 kHz. Another sample rate gets converted in the edit or plays wrong.",
              "File > Render: sample rate 48000. Check the project sample rate in Project Settings.");
    h("bits", "24 bit leave enough headroom. MP3 or AAC lose detail the mix needs.",
              "File > Render: format WAV, WAV bit depth 24 bit PCM.");
    h("channels", "The channel format has to match the spec, or the sound lands on the wrong tracks in the edit.",
                  "File > Render: channels Stereo (or 6 for 5.1); the master needs the same channel count.");
    h("length", "Sound and picture have to be the same length, or the sync is off at the end.",
                "Set the time selection exactly to the picture length and choose Bounds: Time selection in the render dialog.");
    h("lufs", "Broadcasters and festivals ask for a fixed loudness (EBU R128: -23 LUFS). Too loud gets rejected or turned down hard.",
              "Measure on the master with a loudness meter (e.g. JS: Loudness Meter) and adjust the master or the groups until the integrated value fits.");
    h("lra", "The loudness range shows the distance between quiet and loud parts. Too wide, and quiet dialogue gets lost.",
             "Lift quiet passages, tame loud ones: volume automation and gentle compression on the groups.");
    h("stmax", "Single very loud moments feel unpleasant in the cinema and on TV and can break the spec.",
               "Listen to the place and catch it with volume automation or a compressor on the group.");
    h("tp", "Above the true peak limit the signal distorts after conversion or encoding (streaming, TV).",
            "A true peak limiter as the last plugin on the master, ceiling -1 dBTP (or the spec).");
    h("clip", "Clipping is audible distortion and cannot be repaired afterwards.",
              "Find the marked places and lower the track or group before the limiter. The master stays below 0 dBFS.");
    h("gaps", "Digital silence in the middle of a film stands out at once. Usually ambience is missing or a cut is open.",
              "Find the place in the project, run the ambience through or close the gap. Watch for empty items and fades.");
    h("stereo", "A mono mix delivered as stereo (left equals right) wastes space or shows a render mistake.",
                "Check panning and stereo ambiences; choose Stereo in the render dialog, not Mono.");
    h("phase", "Out-of-phase parts disappear when someone listens in mono (phone, TV speaker).",
               "Switch the master to mono for a moment. On suspicious tracks check the polarity (Ø) and stereo effects.");
    h("layout", "In 5.1 the channel order has to be right (L R C LFE Ls Rs), or the dialogue comes from the wrong speaker.",
                "Master on 6 channels, use the surround panner and check the order in the render dialog.");
    h("lfe", "Only lows below 120 Hz belong in the LFE. Everything above sounds wrong and is missing in the downmix.",
             "A low-pass at 120 Hz on the LFE send or channel.");
    h("center", "In 5.1 dialogue belongs in the centre, so everyone in the room understands it.",
                "Put the dialogue tracks in the centre with the surround panner.");
    h("surrounds", "Empty surrounds mean the 5.1 mix does not use the room.",
                   "Spread ambience and music to the rear with the surround panner too.");
    h("front", "An empty front channel points to a routing problem.",
               "Check the routing and panners of the groups and the channel mapping on the master.");
    h("downmix", "Many will hear the film as a stereo downmix. If it gets too loud, it distorts there.",
                 "Pull the centre and surrounds back a little or add a limiter on the master; listen to the downmix briefly.");
    h("data", "The file holds encoded data (e.g. Dolby E) instead of audible sound, so nobody can play it.",
              "Render a normal PCM WAV, not the encoded stream.");
    h("me", "An M&E mix (music and effects) is for the dubbed version. Understandable dialogue in it gets in the way of the new language.",
            "Listen to the marked places, mute the dialogue and replace missing effects or ambience.");
    h("music", "If the beat jumps at a cut, you hear the cut. A loop with an offset stumbles on every repeat.",
               "Put cuts on the beat (snap to the grid in bars), keep crossfades short; set the loop point on a bar line.");
    h("sense", "Unclear or faulty sentences pull attention away from the film. (A hint from a language model: it can be wrong.)",
               "Listen to the place. If the sentence really is wrong: use another take or record it again.");
    return t;
}

static bool& textsLoaded() { static bool b = false; return b; }

std::map<juce::String, LangTexts>& store() {
    static std::map<juce::String, LangTexts> s;
    if (!textsLoaded()) {
        textsLoaded() = true;
        s["de"] = defaultsDe();
        s["en"] = defaultsEn();
        // Bernd's edits: a language's phrases and / or help replace the defaults as a whole
        const juce::var v = juce::JSON::parse(textsFile());
        for (const char* lang : { "de", "en" }) {
            const juce::var l = v[lang];
            if (auto* ps = l["phrases"].getArray()) {
                s[lang].phrases.clear();
                for (auto& g : *ps) {
                    PhraseGroup pg; pg.name = g["name"].toString();
                    if (auto* ls = g["lines"].getArray()) for (auto& x : *ls) pg.lines.add(x.toString());
                    s[lang].phrases.push_back(pg);
                }
            }
            if (auto* o = l["help"].getDynamicObject()) {
                s[lang].help.clear();
                for (auto& kv : o->getProperties()) s[lang].help[kv.name.toString()] = { kv.value["why"].toString(), kv.value["how"].toString() };
            }
        }
    }
    return s;
}

juce::String key(const juce::String& lang) { return lang == "de" ? "de" : "en"; }

void save() {
    auto* root = new juce::DynamicObject();
    for (auto& [lang, t] : store()) {
        auto* l = new juce::DynamicObject();
        juce::Array<juce::var> ps;
        for (auto& g : t.phrases) {
            auto* go = new juce::DynamicObject();
            go->setProperty("name", g.name);
            juce::Array<juce::var> ls; for (auto& x : g.lines) ls.add(x);
            go->setProperty("lines", ls);
            ps.add(juce::var(go));
        }
        l->setProperty("phrases", ps);
        auto* ho = new juce::DynamicObject();
        for (auto& [id, h] : t.help) {
            auto* x = new juce::DynamicObject();
            x->setProperty("why", h.why); x->setProperty("how", h.how);
            ho->setProperty(id, juce::var(x));
        }
        l->setProperty("help", juce::var(ho));
        root->setProperty(lang, juce::var(l));
    }
    textsFile().replaceWithText(juce::JSON::toString(juce::var(root)));
}

// the check names in the editable text (only to read; the id in front counts)
const char* checkName(const juce::String& id, bool de) {
    static const std::map<juce::String, std::pair<const char*, const char*>> names = {
        { "rate", { "Abtastrate", "Sample rate" } }, { "bits", { "Bittiefe", "Bit depth" } }, { "channels", { "Kanäle", "Channels" } },
        { "length", { "Länge", "Length" } }, { "lufs", { "Lautheit (integriert)", "Integrated loudness" } }, { "lra", { "Loudness Range", "Loudness range" } },
        { "stmax", { "Max. Short-term", "Max short-term" } }, { "tp", { "True Peak", "True peak" } }, { "clip", { "Clipping", "Clipping" } },
        { "gaps", { "Aussetzer", "Dropouts" } }, { "stereo", { "Stereo", "Stereo" } }, { "phase", { "Korrelation", "Correlation" } },
        { "layout", { "5.1-Reihenfolge", "5.1 order" } }, { "lfe", { "LFE", "LFE" } }, { "center", { "Center", "Centre" } },
        { "surrounds", { "Surrounds", "Surrounds" } }, { "front", { "Front", "Front" } }, { "downmix", { "Stereo-Downmix", "Stereo downmix" } },
        { "data", { "Codierte Streams", "Encoded streams" } }, { "me", { "M&E: kein Dialog", "M&E: no dialogue" } },
        { "music", { "Musikschnitt", "Music cut" } }, { "sense", { "Sprache: Sinn und Grammatik", "Speech: sense and grammar" } },
    };
    auto it = names.find(id);
    return it == names.end() ? "" : (de ? it->second.first : it->second.second);
}

} // namespace

bool sameGroup(const juce::String& a, const juce::String& b) {
    if (a.trim().equalsIgnoreCase(b.trim())) return true;
    // the built-in criteria and "General" in both languages
    static const char* pairs[][2] = { { "General", "Allgemein" }, { "Technical", "Technik" }, { "Sound design", "Sounddesign" }, { "Overall impression", "Gesamteindruck" } };
    for (auto& p : pairs) {
        const bool inA = a.equalsIgnoreCase(p[0]) || a.equalsIgnoreCase(p[1]);
        const bool inB = b.equalsIgnoreCase(p[0]) || b.equalsIgnoreCase(p[1]);
        if (inA && inB) return true;
    }
    return false;
}

// read texts.json again (after an import of settings)
void reloadTexts() { textsLoaded() = false; store(); }

juce::File textsFile() { return appDataFolder().getChildFile("texts.json"); }

const std::vector<PhraseGroup>& phrases(const juce::String& lang) { return store()[key(lang)].phrases; }

CheckHelp checkHelp(const juce::String& lang, const juce::String& id) {
    auto& h = store()[key(lang)].help;
    auto it = h.find(id);
    return it == h.end() ? CheckHelp() : it->second;
}

juce::String phrasesAsText(const juce::String& lang) {
    juce::String s;
    for (auto& g : phrases(lang)) {
        if (s.isNotEmpty()) s << "\n";
        s << "[" << g.name << "]\n";
        for (auto& x : g.lines) s << x << "\n";
    }
    return s;
}

juce::String helpAsText(const juce::String& lang) {
    const bool de = key(lang) == "de";
    juce::String s;
    // in the order of the findings, then any others
    static const char* order[] = { "rate", "bits", "channels", "length", "lufs", "lra", "stmax", "tp", "clip", "gaps", "stereo", "phase",
                                   "layout", "lfe", "center", "surrounds", "front", "downmix", "data", "me", "music", "sense" };
    auto& all = store()[key(lang)].help;
    std::vector<std::pair<juce::String, CheckHelp>> list;
    for (auto* id : order) if (auto it = all.find(id); it != all.end()) list.push_back(*it);
    for (auto& kv : all) if (std::find_if(list.begin(), list.end(), [&](auto& x) { return x.first == kv.first; }) == list.end()) list.push_back(kv);
    for (auto& [id, h] : list) {
        if (s.isNotEmpty()) s << "\n";
        s << "[" << id << " · "_u << juce::String::fromUTF8(checkName(id, de)) << "]\n";   // i18n: no
        s << (de ? "Warum: " : "Why: ") << h.why << "\n" << (de ? "Wie: " : "How: ") << h.how << "\n";
    }
    return s;
}

void setPhrasesFromText(const juce::String& lang, const juce::String& text) {
    std::vector<PhraseGroup> out;
    for (auto line : juce::StringArray::fromLines(text)) {
        line = line.trim();
        if (line.isEmpty()) continue;
        if (line.startsWithChar('[') && line.endsWithChar(']')) { out.push_back({ line.substring(1, line.length() - 1).trim(), {} }); continue; }
        if (out.empty()) out.push_back({ key(lang) == "de" ? "Allgemein" : "General", {} });   // i18n: no (the group's name)
        out.back().lines.add(line);
    }
    store()[key(lang)].phrases = out;
    save();
}

void setHelpFromText(const juce::String& lang, const juce::String& text) {
    std::map<juce::String, CheckHelp> out;
    juce::String id;
    for (auto line : juce::StringArray::fromLines(text)) {
        line = line.trim();
        if (line.isEmpty()) continue;
        if (line.startsWithChar('[')) { id = line.substring(1).upToFirstOccurrenceOf(" ", false, false).upToFirstOccurrenceOf("]", false, false).trim(); continue; }
        if (id.isEmpty()) continue;
        auto after = [&](const char* a, const char* b) -> juce::String {
            for (const char* p : { a, b }) if (line.startsWithIgnoreCase(p)) return line.substring((int)strlen(p)).trim();
            return {};
        };
        if (auto w = after("Warum:", "Why:"); w.isNotEmpty()) out[id].why = w;
        else if (auto h = after("Wie:", "How:"); h.isNotEmpty()) out[id].how = h;
        else if (out[id].how.isNotEmpty()) out[id].how << " " << line;   // a line more: belongs to the last part
        else out[id].why << (out[id].why.isEmpty() ? "" : " ") << line;
    }
    store()[key(lang)].help = out;
    save();
}

void resetTexts(const juce::String& lang, bool phrasesToo, bool helpToo) {
    const LangTexts d = key(lang) == "de" ? defaultsDe() : defaultsEn();
    if (phrasesToo) store()[key(lang)].phrases = d.phrases;
    if (helpToo) store()[key(lang)].help = d.help;
    save();
}

} // namespace mark
