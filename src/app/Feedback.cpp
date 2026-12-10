#include "Lang.h"
#include "Feedback.h"
#include "Texts.h"
#include <cstring>
#include "Export.h"
#include "Theme.h"
#include "History.h"
#include <cmath>
#include <map>
#include <algorithm>

#ifndef MARK_VERSION_STRING
 #define MARK_VERSION_STRING "0.0.0"
#endif

namespace mark {

static juce::String u(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }
static juce::String esc(const juce::String& s) {
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace("\"", "&quot;");
}
// a marker's voice note as the student gets it: <name>_note03.wav, next to the feedback sheet (same name as the sheet)
static juce::String voiceNoteName(const Item& it, const Marker& m, const SheetLayout& l) {
    return exportBaseName(it, l) + "_note" + juce::String(m.id).paddedLeft('0', 2) + ".wav";
}
// numbers the German way (comma) in German sheets
static juce::String num(double v, bool de, int dec = 1) {
    juce::String s(formatNumber(v, dec));
    return de ? s.replaceCharacter('.', ',') : s;
}
// a decimal point between two digits becomes a comma (German); other points stay ("neg.")
static juce::String deDecimals(const juce::String& in) {
    juce::String o;
    for (int i = 0; i < in.length(); ++i) {
        const auto c = in[i];
        if (c == '.' && i > 0 && i + 1 < in.length() && juce::CharacterFunctions::isDigit(in[i - 1]) && juce::CharacterFunctions::isDigit(in[i + 1])) o << ',';
        else o << juce::String::charToString(c);
    }
    return o;
}
// the standard criteria in German
static juce::String criterionName(const std::string& n, bool de) {
    if (de) {
        if (n == "Technical") return "Technik";
        if (n == "Sound design") return "Sound Design";
        if (n == "Overall impression") return "Gesamteindruck";
    }
    return u(n);
}

// ---- the checks in the student's language ----
struct CheckText { juce::String label, hint; };

static CheckText checkText(const Check& c, const Item& it, const Preset& p, bool de) {
    const auto& r = it.report;
    const juce::String value = de ? deDecimals(u(c.value)) : u(c.value);
    if (!de) return { u(c.label) + ": " + value, u(c.hint) };
    const juce::String id(c.id);
    juce::String label, hint;
    if (id == "rate")      { label = "Abtastrate: " + value; hint = "Bitte mit " + num(p.sampleRate / 1000.0, true) + " kHz abgeben."; }
    else if (id == "bits") { label = r.lossy ? "Format: komprimiert (MP3/AAC)" : "Bittiefe: " + value; hint = "Bitte mit mindestens " + juce::String(p.minBits) + " bit abgeben."; }
    else if (id == "channels") { label = "Kanäle: "_u + value.replace("Stereo", "Stereo").replace("Mono", "Mono"); hint = "Bitte im richtigen Kanalformat abgeben."; }
    else if (id == "length") { label = "Länge: "_u + value; hint = "Die Länge stimmt nicht mit der Vorgabe überein."_u; }
    else if (id == "lufs") {
        label = "Lautheit (integriert): " + value;
        const double d = r.integratedLufs - p.targetLufs;
        hint = r.integratedLufs < -900 ? juce::String("Die Datei ist stumm.")
             : num(std::abs(d), true) + (d > 0 ? " LU zu laut" : " LU zu leise") + ", Ziel " + num(p.targetLufs, true, 0) + " LUFS.";
    }
    else if (id == "tp")    { label = "True Peak: " + value; hint = "Spitzen bitte bei höchstens "_u + num(p.truePeakMax, true) + " dBTP halten (Limiter)."; }
    else if (id == "lra")   { label = "Loudness Range: " + value; }
    else if (id == "stmax") { label = "Max. Short-term: " + value; }
    else if (id == "clip")  { label = "Clipping (Übersteuerung): "_u + (r.clippedRuns == 0 ? juce::String("keine") : juce::String(r.clippedRuns) + (r.clippedRuns == 1 ? " Stelle" : " Stellen")); hint = "Den Pegel vor dem Limiter senken."; }
    else if (id == "gaps")  { int n = 0; for (auto& e : r.events) if (e.kind == Event::Kind::SilenceGap) ++n; label = "Aussetzer (digitale Stille): " + (n == 0 ? juce::String("keine") : juce::String(n)); hint = "Stille mitten in der Mischung: fehlt hier Atmo, oder ist ein Schnitt offen?"; }
    else if (id == "stereo") {
        label = r.silentChannel >= 0 ? juce::String("Stereo: ein Kanal ist leer") : r.identicalChannels ? juce::String("Stereo: Mono als Stereo") : juce::String("Stereo: echtes Stereo");
        hint = r.silentChannel >= 0 ? "Ein Kanal ist leer." : "Links und rechts sind identisch.";
    }
    else if (id == "layout") {
        label = r.layout == Audio::Layout::SplitMono ? "5.1-Dateien: " + value.replace("mono files", "Mono-Dateien").replace("missing", "es fehlt").replace("lengths differ", "Längen unterschiedlich"_u).replace("split", "einzeln")
                                                     : "5.1-Reihenfolge: "_u + value.replace("interleaved", "interleaved").replace("order unclear", "Reihenfolge unklar");
        hint = r.layout == Audio::Layout::SplitMono ? "Ein 5.1-Set braucht sechs gleich lange Dateien: L, R, C, LFE, Ls, Rs."_u
                                                    : juce::String("Bitte in der Reihenfolge ") + (p.surroundOrder == 2 ? "Film (L C R Ls Rs LFE)" : "ITU/SMPTE (L R C LFE Ls Rs)") + " abgeben.";
    }
    else if (id == "lfe")      { label = "LFE: " + value.replace("empty", "leer").replace("low end only", "nur Tiefen").replace("above", "über"_u); hint = "Im LFE nur Tiefen: Tiefpass bei 120 Hz."_u; }
    else if (id == "center")   { label = "Center: " + value.replace("empty", "leer").replace("peak", "Spitze"); hint = "Der Center ist leer: Dialog gehört normalerweise in den C."_u; }
    else if (id == "surrounds"){ label = "Surrounds: " + value.replace("empty", "leer").replace("used", "genutzt"); hint = "Ls/Rs sind leer: ist das wirklich eine 5.1-Mischung?"_u; }
    else if (id == "front")    { label = "Front: " + value.replace("empty", "leer"); hint = "Ein Frontkanal ist leer."_u; }
    else if (id == "downmix")  { label = "Stereo-Downmix: " + value; hint = "Der Stereo-Downmix (ITU) ist zu laut: Center oder Surrounds absenken."_u; }
    else if (id == "me")       { label = "Dialog im M&E: " + value; hint = "In einer M&E-Mischung darf kein verständlicher Dialog sein: die markierten Stellen anhören und den Dialog entfernen."_u; }
    else if (id == "phase") { label = "Korrelation: " + value.replace("neg.", "neg."); hint = r.correlation < 0 ? "Links und rechts löschen sich in Mono aus: Polarität prüfen."_u : "Gegenphasige Stellen: in Mono abhören."_u; }
    else if (id == "rpp_solo")   { label = "REAPER: Spuren auf Solo: " + value; hint = "Im Render sind nur die Solo-Spuren. Absicht?"; }
    else if (id == "rpp_muted")  { label = "REAPER: stumme Items: " + value.replace("items", "Items").replace("item", "Item"); hint = "Stumme Spuren und Items sind nicht im Render."; }
    else if (id == "rpp_after")  { label = "REAPER: Items nach dem Ende: " + value.replace("items", "Items").replace("item", "Item"); hint = "Diese Items beginnen nach dem Ende der Datei: ist der Render-Bereich zu kurz?"; }
    else if (id == "rpp_before") { label = "REAPER: Items vor dem Anfang: " + value.replace("items", "Items").replace("item", "Item"); hint = "Diese Items enden, bevor die Datei beginnt: stimmt der Render-Bereich?"; }
    else { label = u(c.label) + ": " + value; hint = u(c.hint); }
    return { label, hint };
}

static juce::String markerText(const Marker& m, bool de) {
    if (!de || !m.automatic) return u(m.text);
    if (m.check == "tp") {
        const double v = std::ceil(m.value * 10.0 - 1e-9) / 10.0 + 0.0;   // like the marker: rounded up
        return "True Peak " + juce::String(std::abs(v) < 0.05 ? 0.0 : v, 1).replaceCharacter('.', ',') + " dBTP";
    }
    if (m.check == "clip") return m.value > 1 ? "Clipping (" + juce::String((int)m.value) + "x)" : juce::String("Clipping");
    if (m.check == "gaps") return "Aussetzer " + num(m.value, true) + " s";
    if (m.check == "phase") return "Gegenphasig (Korrelation " + num(m.value, true, 2) + ")";
    return u(m.text);
}

static juce::String qcText(Verdict v, bool de) {
    switch (v) {
        case Verdict::Approved: return de ? "Freigegeben" : "Approved";
        case Verdict::ApprovedWithNotes: return de ? "Freigegeben mit Anmerkungen" : "Approved with notes";
        case Verdict::NeedsCorrection: break;
    }
    return de ? "Bitte korrigieren" : "Please correct";
}

// "<name>.html": the layout's file name pattern, standard "<the submitted file's name>_feedback" (Bernd's wish, 2026-12-07);
// in a Moodle folder the name has Moodle's own prefix already taken off (that is the folder's name)
juce::String feedbackFileName(const Item& it, const juce::String&, bool oneFolder, const SheetLayout* layout) {
    return exportBaseName(it, layout ? *layout : activeSheetLayout(SheetKind::Feedback), oneFolder) + ".html";
}

// the sheet's blocks (the layout decides which are shown, in which order and how they look)
SheetContent feedbackContent(const Item& it, const Preset& p, const FeedbackInfo& info, const SheetLayout& l) {
    const bool de = info.lang == "de";
    const Verdict qc = it.qc();
    const Result& res = it.result;
    const Grading& g = p.grading;
    SheetContent c;
    c.lang = de ? "de" : "en";
    c.title = "Feedback - " + it.displayName();
    c.values["course"] = info.course;
    c.values["teacher"] = info.teacher;
    c.values["file"] = it.file.getFileName();
    c.values["exercise"] = T(u(p.name));
    c.values["csv"] = markersFileFor(it, juce::File(), &l).getFileName();   // the marker file the student gets
    c.values["first"] = greetingName(it);   // the call name, else the first name
    auto qcCol = [&](Verdict v) { return sheetStatusColour(l, v == Verdict::Approved ? 0 : v == Verdict::ApprovedWithNotes ? 1 : 2); };

    {
        juce::String h;
        // the heading ("Hallo {first},") comes from the layout; here the line under it
        h << "<div class=\"sub\">" << (de ? "hier ist das Feedback zu deiner Abgabe " : "here is the feedback on your submission ") << "<b>" << esc(it.file.getFileName()) << "</b>"
          << (info.course.isNotEmpty() ? " &middot; " + esc(info.course) : juce::String()) << ".</div>";
        c.blocks["greeting"] = h;
    }
    // the verdict: in the points row (middle or right) or as its own block (placed with the block list, aligned left/centre/right)
    const juce::String verdict = sheetStatusBanner(l, qc == Verdict::Approved ? 0 : qc == Verdict::ApprovedWithNotes ? 1 : 2, qcText(qc, de));
    const bool inRow = l.statusPos <= 1;
    const juce::String banner = inRow ? verdict : juce::String();
    if (!inRow) c.blocks["status"] = "<div class=\"stblock\" style=\"text-align:" + juce::String(l.statusPos == 2 ? "left" : l.statusPos == 3 ? "center" : "right") + "\">" + verdict + "</div>";

    // the result
    {
        juce::String h;
        if (qc != Verdict::NeedsCorrection) {
            h << "<div class=\"result" << (l.statusPos == 1 ? " vr" : "") << "\">" << banner << "<div class=\"rl\"><span class=\"big\">";
            if (g.mode == Grading::Mode::Grade) h << (de ? "Note " : "Grade ") << res.grade << " &middot; " << esc(u(de ? res.gradeLabelDe : res.gradeLabelEn));
            else h << num(res.exercisePoints, de) << (de ? " von " : " of ") << num(g.pointsMax, de) << (de ? " Punkten" : " points");
            h << "</span><br><span class=\"muted pc\">" << num(res.percent, de) << " %";
            if (res.latePenaltyPercent > 0) h << (de ? " (Abzug Verspätung "_u : " (late penalty ") << num(res.latePenaltyPercent, de) << " %)";
            h << "</span></div><span class=\"pill\" style=\"--c:" << sheetStatusColour(l, res.passed ? 0 : 2) << "\">" << (res.passed ? (de ? "Bestanden" : "Passed") : (de ? "Nicht bestanden" : "Not passed")) << "</span></div>";
        } else {
            h << "<div class=\"result\">" << banner << "<span class=\"muted only\">" << (de ? "Diese Abgabe kann so noch nicht bewertet werden. Bitte korrigiere die Punkte unten und gib neu ab."
                                                                : "This submission cannot be graded yet. Please fix the points below and hand it in again.") << "</span></div>";
        }
        c.blocks["result"] = h;
    }

    // the teacher's comment
    if (!it.comment.empty())
        c.blocks["comment"] = "<div class=\"comment\">" + esc(u(it.comment)) + "</div>";

    // what to fix, what to listen to, tips, what is fine
    auto listSection = [&](const char* id, const juce::StringArray& lines) {   // the heading comes from the layout
        if (lines.isEmpty()) return;
        juce::String h;
        h << "<ul>\n";
        for (auto& line : lines) h << "<li>" << line << "</li>\n";
        h << "</ul>";
        c.blocks[id] = h;
    };
    juce::StringArray fix, listen, hints, tips, fine;
    for (const auto& ch : it.checks) {
        const auto t = checkText(ch, it, p, de);
        if (ch.status == Status::Fail) fix.add(esc(t.label) + (t.hint.isNotEmpty() ? " <span class=\"muted\">&middot; " + esc(t.hint) + "</span>" : juce::String()));
        else if (ch.status == Status::Warn) listen.add(esc(t.label) + (t.hint.isNotEmpty() ? " <span class=\"muted\">&middot; " + esc(t.hint) + "</span>" : juce::String()));
        else if (ch.status == Status::Pass) fine.add(esc(t.label));
    }
    auto tcOf = [&](const Marker& m) {
        juce::String tc = "<span class=\"tc\">" + esc(juce::String(formatTimecode(it.tcStart + m.time, info.fps)));
        if (m.end > m.time) tc << " &ndash; " << esc(juce::String(formatTimecode(it.tcStart + m.end, info.fps)));
        return tc + "</span>";
    };
    for (const auto& m : it.markers) {
        // hint markers and the REAPER project's notes are for the teacher's orientation, not the student's sheet
        if (m.ignored || m.check == "hint" || m.check == "dup" || juce::String(m.check).startsWith("rpp_")) continue;
        juce::String line = tcOf(m) + esc(markerText(m, de));
        if (!m.voiceNote.empty() && juce::File(u(m.voiceNote)).existsAsFile())   // the recording comes along in the folder
            line << " <span class=\"muted\">&middot; " << (de ? "Sprachnotiz: " : "Voice note: ") << esc(voiceNoteName(it, m, l)) << "</span>";
        if (!m.automatic) tips.add(line);
        else if (m.status == Status::Fail) fix.add(line);
        else if (m.status == Status::Info) hints.add(line);   // music and speech hints: to listen to, not faults
        else listen.add(line);
    }
    listSection("fix", fix);
    if (!hints.isEmpty()) {   // after the warnings, kindly worded: listen to it, it is not a fault
        if (!listen.isEmpty()) listen.add("<div class=\"sep\">" + (de ? "Zum Anhören (Hinweise, kein Fehler):"_u : juce::String("To listen to (hints, not faults):")) + "</div>");
        else listen.add("<div class=\"sep\">" + (de ? "Hör dir diese Stellen an (Hinweise, kein Fehler):"_u : juce::String("Listen to these places (hints, not faults):")) + "</div>");
        listen.addArray(hints);
    }
    listSection("listen", listen);

    // ---- what matters most: up to three points (fails first, then warnings), each with why and how ----
    {
        juce::String h;
        int n = 0;
        for (Status want : { Status::Fail, Status::Warn }) {
            for (const auto& ch : it.checks) {
                if (ch.status != want || n >= 3) continue;
                const auto t = checkText(ch, it, p, de);
                const CheckHelp help = checkHelp(de ? "de" : "en", juce::String(ch.id));
                // where to start listening: the first marker of the check (true peak: the highest one)
                const Marker* first = nullptr;
                for (const auto& m : it.markers) {
                    if (m.check != ch.id || m.ignored) continue;
                    if (!first || (ch.id == "tp" && m.value > first->value)) first = &m;
                    if (ch.id != "tp") break;
                }
                h << "<div class=\"pt\"><div class=\"no\">" << ++n << "</div><div>";
                h << "<div class=\"what\">" << (first ? tcOf(*first) : juce::String()) << esc(t.label)
                  << (t.hint.isNotEmpty() ? " <span class=\"muted\" style=\"font-weight:400\">&middot; " + esc(t.hint) + "</span>" : juce::String()) << "</div>";
                if (help.why.isNotEmpty()) h << "<div class=\"why\"><b>" << (de ? "Warum: " : "Why: ") << "</b>" << esc(help.why) << "</div>";
                if (help.how.isNotEmpty()) h << "<div class=\"how\"><b>" << (de ? "So geht's in REAPER: " : "How in REAPER: ") << "</b>" << esc(help.how) << "</div>";
                h << "</div></div>\n";
            }
        }
        if (n == 0) h << "<div class=\"muted\">" << (de ? "Technisch ist alles im Rahmen der Vorgaben." : "Technically everything is within the spec.") << "</div>";
        c.blocks["top3"] = h;
    }
    c.appendix = p.sheetAppendix;
    listSection("tips", tips);
    if (!fine.isEmpty()) c.blocks["fine"] = "<div class=\"muted\">" + fine.joinIntoString(" &middot; ") + "</div>";

    // the criteria
    if (qc != Verdict::NeedsCorrection && !g.criteria.empty()) {
        // one row per criterion: name, a plain bar, the points
        juce::String h;
        h << "<div class=\"crit\">\n";
        for (size_t i = 0; i < g.criteria.size() && i < res.points.size(); ++i) {
            const double frac = g.criteria[i].maxPoints > 0 ? juce::jlimit(0.0, 1.0, res.points[i] / g.criteria[i].maxPoints) : 0.0;
            h << "<div>" << esc(criterionName(g.criteria[i].name, de)) << "</div><div class=\"bar\"><span style=\"width:" << juce::String(frac * 100.0, 1) << "%\"></span></div>"
              << "<div class=\"n\">" << num(res.points[i], de) << " / " << num(g.criteria[i].maxPoints, de) << "</div>\n";
        }
        h << "<div class=\"tot\">" << (de ? "Gesamt" : "Total") << "</div><div class=\"tot\"></div><div class=\"n tot\">" << num(res.total, de) << " / " << num(res.totalMax, de) << "</div>\n</div>";
        c.blocks["criteria"] = h;
    }
    // the hint at the bottom: the layout's own text replaces it (placeholders as everywhere, also {csv})
    c.blocks["reaper"] = "<div class=\"small muted\">" + esc(sheetDefaultText(SheetKind::Feedback, "reaper", de).replace("{csv}", c.values["csv"])) + "</div>";
    return c;
}

juce::String feedbackHtml(const Item& it, const Preset& p, const FeedbackInfo& info, const SheetLayout* layout) {
    const SheetLayout l = layout ? *layout : activeSheetLayout(SheetKind::Feedback);
    return renderSheet(l, feedbackContent(it, p, info, l));
}

juce::String moodleGrade(const Item& it, const Preset& p) {
    if (it.state != Item::State::Ready || it.qc() == Verdict::NeedsCorrection) return {};
    if (p.grading.mode == Grading::Mode::Grade) {
        switch (p.grading.moodleGradeAs) {
            case 1: return u(it.result.gradeLabelEn);
            case 2: return juce::String(it.result.grade);
            case 3: return juce::String(formatNumber(it.result.percent, 2));
            default: return u(it.result.gradeLabelDe);
        }
    }
    return juce::String(formatNumber(it.result.exercisePoints, 2));
}

juce::String moodleComment(const Item& it, const Preset& p, const FeedbackInfo& info) {
    const bool de = info.lang == "de";
    juce::String c = qcText(it.qc(), de);
    if (it.qc() != Verdict::NeedsCorrection) {
        if (p.grading.mode == Grading::Mode::Grade) c << " · "_u << (de ? "Note " : "Grade ") << it.result.grade << " (" << u(de ? it.result.gradeLabelDe : it.result.gradeLabelEn) << ")";
        else c << " · "_u << num(it.result.exercisePoints, de) << (de ? " von " : " of ") << num(p.grading.pointsMax, de) << (de ? " Punkten" : " points");
    }
    c << " · "_u << (de ? "Details im Feedback-Dokument." : "Details in the feedback file.");
    return c;
}


// ---------------------------------------------------------------------------------------------------------------------
// The class report (one HTML file, offline, printable): numbers, what went wrong most often, what to teach next, all
// students in a table. Names can be hidden with one switch, for showing it in class.
juce::String statisticsHtml(Library& lib, const FeedbackInfo& info, const juce::String& exercise) {
    const bool de = info.lang == "de";
    const Preset& p = lib.presets()[(size_t)lib.presetIndex()];
    const Grading& g = p.grading;
    auto L = [de](const juce::String& d, const juce::String& e) { return de ? d : e; };   // German literals with _u
    const juce::String blue = "#4170C8", ok = "#2f7a43", warn = "#b35c1e", fail = "#c0392b", grey = "#55606b", line = "#d0d4d8";

    std::vector<const Item*> ready;
    for (int i = 0; i < lib.size(); ++i) if (lib.at(i).state == Item::State::Ready) ready.push_back(&lib.at(i));
    const int n = (int)ready.size();
    std::vector<double> pct;
    int qcN[3] = { 0, 0, 0 }, passed = 0;
    for (auto* it : ready) {
        ++qcN[(int)it->qc()];
        if (it->qc() == Verdict::NeedsCorrection) continue;
        pct.push_back(it->result.percent);
        if (it->result.passed) ++passed;
    }
    auto mean = [](const std::vector<double>& v) { double s = 0; for (double x : v) s += x; return v.empty() ? 0.0 : s / (double)v.size(); };
    auto median = [](std::vector<double> v) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); const size_t m = v.size() / 2; return v.size() % 2 ? v[m] : 0.5 * (v[m - 1] + v[m]); };

    // what went wrong: per check, how many students got a warning or a fail
    struct Count { juce::String name; juce::String id; int warn = 0, fail = 0; int total() const { return warn + fail; } };
    std::vector<Count> counts;
    for (auto* it : ready)
        for (const auto& c : it->checks) {
            if (c.status != Status::Warn && c.status != Status::Fail) continue;
            auto pos = std::find_if(counts.begin(), counts.end(), [&](const Count& x) { return x.id == juce::String(c.id); });
            if (pos == counts.end()) {
                Count k; k.id = c.id;
                k.name = checkText(c, *it, p, de).label.upToFirstOccurrenceOf(":", false, false).trim();
                counts.push_back(k); pos = counts.end() - 1;
            }
            (c.status == Status::Fail ? pos->fail : pos->warn)++;
        }
    std::stable_sort(counts.begin(), counts.end(), [](const Count& a, const Count& b) { return a.total() > b.total(); });

    juce::String h;
    h << "<!DOCTYPE html>\n<html lang=\"" << info.lang << "\"><head><meta charset=\"utf-8\"><title>" << esc(exercise) << " - " << L("Klassenbericht", "Class report") << "</title>\n<style>\n"
      << "body{font-family:-apple-system,'Helvetica Neue',Arial,sans-serif;color:#1e2124;background:#fff;margin:0;padding:32px 40px;max-width:1000px}\n"
      << "h1{font-size:22px;margin:0 0 4px}h2{font-size:15px;margin:28px 0 10px}.muted{color:#55606b}.small{font-size:12px}\n"
      << ".tiles{display:flex;gap:12px;flex-wrap:wrap;margin-top:18px}.tile{border:1px solid " << line << ";padding:10px 14px;min-width:120px}"
      << ".tile .v{font:600 22px 'SF Mono',Menlo,monospace}.tile .k{font-size:12px;color:#55606b;margin-top:2px}\n"
      << "table{border-collapse:collapse;width:100%;font-size:13px}td,th{border-bottom:1px solid " << line << ";padding:5px 6px;text-align:left}th{font-weight:600;color:#55606b}"
      << "td.n{font-family:'SF Mono',Menlo,monospace;text-align:right}\n"
      << ".teach{border-left:3px solid " << blue << ";padding:6px 12px;margin:8px 0;background:#f4f7fb}.teach[contenteditable]:focus{outline:1px dashed " << blue << "}\n"
      << ".switch{float:right;font-size:13px}svg text{font-family:-apple-system,'Helvetica Neue',Arial,sans-serif}\n"
      << "@media print{.switch{display:none}body{padding:0}}\n</style></head><body>\n";
    h << "<label class=\"switch\"><input type=\"checkbox\" id=\"hide\" onchange=\"document.body.classList.toggle('anon',this.checked)\"> " << L("Namen ausblenden (für die Klasse)"_u, "Hide names (for the class)") << "</label>\n";
    h << "<style>.anon .nm{display:none}.anon .anonym{display:inline}.anonym{display:none}</style>\n";
    h << "<h1>" << esc(exercise) << "</h1><div class=\"muted small\">" << L("Klassenbericht", "Class report") << " &middot; " << esc(juce::Time::getCurrentTime().formatted("%d.%m.%Y"))
      << (info.course.isNotEmpty() ? " &middot; " + esc(info.course) : juce::String()) << (info.teacher.isNotEmpty() ? " &middot; " + esc(info.teacher) : juce::String()) << "</div>\n";

    // the numbers
    h << "<div class=\"tiles\">";
    auto tile = [&](const juce::String& v, const juce::String& k) { h << "<div class=\"tile\"><div class=\"v\">" << v << "</div><div class=\"k\">" << k << "</div></div>"; };
    tile(juce::String(n), L("Abgaben", "Submissions"));
    tile(num(mean(pct), de, 0) + " %", L("Durchschnitt", "Average"));
    tile(num(median(pct), de, 0) + " %", L("Median", "Median"));
    tile(pct.empty() ? juce::String("-") : num(100.0 * passed / (double)std::max(1, n), de, 0) + " %", L("bestanden", "passed"));
    tile("<span style=\"color:" + ok + "\">" + juce::String(qcN[0]) + "</span> / <span style=\"color:" + warn + "\">" + juce::String(qcN[1]) + "</span> / <span style=\"color:" + fail + "\">" + juce::String(qcN[2]) + "</span>",
         L("Freigegeben / Anmerkungen / Korrektur", "Approved / notes / correction"));
    h << "</div>\n";

    // horizontal bars: label, bar, value (one hue; a fail part in red)
    auto bars = [&](const std::vector<std::tuple<juce::String, double, double, juce::String>>& rows, double maxV, const juce::String& unit, const juce::String& colA, const juce::String& colB) {
        const int rowH = 26, labelW = 260, barW = 520, H = rowH * (int)rows.size() + 6;
        h << "<svg width=\"" << labelW + barW + 70 << "\" height=\"" << H << "\" role=\"img\">";
        int y = 2;
        for (const auto& [label, a, b, tip] : rows) {
            const double wa = maxV > 0 ? barW * a / maxV : 0, wb = maxV > 0 ? barW * b / maxV : 0;
            h << "<g><title>" << esc(tip) << "</title>";
            h << "<text x=\"0\" y=\"" << y + 17 << "\" font-size=\"13\">" << esc(label) << "</text>";
            h << "<rect x=\"" << labelW << "\" y=\"" << y + 5 << "\" width=\"" << juce::String(std::max(0.0, wa), 1) << "\" height=\"16\" fill=\"" << colA << "\"/>";
            if (wb > 0) h << "<rect x=\"" << juce::String(labelW + wa + (wa > 0 ? 2 : 0), 1) << "\" y=\"" << y + 5 << "\" width=\"" << juce::String(wb, 1) << "\" height=\"16\" fill=\"" << colB << "\"/>";
            h << "<text x=\"" << juce::String(labelW + wa + wb + 8, 1) << "\" y=\"" << y + 17 << "\" font-size=\"12\" fill=\"#55606b\">" << esc(num(a + b, de, 0) + unit) << "</text></g>";
            y += rowH;
        }
        h << "</svg>\n";
    };

    // what went wrong most often
    h << "<h2>" << L("Was am häufigsten nicht gepasst hat"_u, "What went wrong most often") << "</h2>";
    if (counts.empty()) h << "<div class=\"muted\">" << L("Keine Warnungen oder Fehler.", "No warnings or fails.") << "</div>";
    else {
        std::vector<std::tuple<juce::String, double, double, juce::String>> rows;
        for (size_t i = 0; i < counts.size() && i < 10; ++i)
            rows.emplace_back(counts[i].name, (double)counts[i].fail, (double)counts[i].warn,
                              counts[i].name + ": " + juce::String(counts[i].fail) + (de ? " Fehler, " : " fails, ") + juce::String(counts[i].warn) + (de ? " Warnungen" : " warnings"));
        bars(rows, (double)std::max(1, n), de ? " Pers." : " students", fail, warn);
        h << "<div class=\"small muted\"><span style=\"color:" << fail << "\">&#9632;</span> " << L("Fehler", "Fail") << " &nbsp; <span style=\"color:" << warn << "\">&#9632;</span> "
          << L("Warnung", "Warning") << " &middot; " << L("Anzahl Personen, von ", "number of students, of ") << n << "</div>\n";
    }

    // what to teach next: the three most frequent, with why / how; editable before printing
    h << "<h2>" << L("Was als Nächstes unterrichten"_u, "What to teach next") << " <span class=\"small muted\" style=\"font-weight:400\">" << L("(Text anklickbar und änderbar)"_u, "(click the text to change it)") << "</span></h2>";
    int taught = 0;
    for (const auto& c : counts) {
        if (taught >= 3) break;
        const CheckHelp help = checkHelp(info.lang, c.id);
        h << "<div class=\"teach\" contenteditable=\"true\"><b>" << esc(c.name) << "</b> &middot; " << c.total() << (de ? " von " : " of ") << n
          << (help.why.isNotEmpty() ? "<br>" + esc(help.why) : juce::String()) << (help.how.isNotEmpty() ? "<br><i>" + esc(help.how) + "</i>" : juce::String()) << "</div>\n";
        ++taught;
    }
    if (taught == 0) h << "<div class=\"muted\">-</div>";

    // the criteria: the average share of the points
    if (!g.criteria.empty() && !pct.empty()) {
        h << "<h2>" << L("Kriterien im Durchschnitt", "Criteria on average") << "</h2>";
        std::vector<std::tuple<juce::String, double, double, juce::String>> rows;
        for (size_t i = 0; i < g.criteria.size(); ++i) {
            std::vector<double> v;
            for (auto* it : ready)
                if (it->qc() != Verdict::NeedsCorrection && i < it->result.points.size() && g.criteria[i].maxPoints > 0) v.push_back(100.0 * it->result.points[i] / g.criteria[i].maxPoints);
            const juce::String nm = criterionName(g.criteria[i].name, de);
            rows.emplace_back(nm, mean(v), 0.0, nm + ": " + num(mean(v), de, 0) + " %");
        }
        bars(rows, 100.0, " %", blue, blue);
    }

    // the results: how many in each tenth (or each grade)
    if (!pct.empty()) {
        h << "<h2>" << (g.mode == Grading::Mode::Grade ? L("Notenverteilung", "Grades") : L("Verteilung der Ergebnisse", "Results")) << "</h2>";
        std::vector<std::tuple<juce::String, double, double, juce::String>> rows;
        if (g.mode == Grading::Mode::Grade) {
            std::map<int, int> byGrade;
            for (auto* it : ready) if (it->qc() != Verdict::NeedsCorrection) byGrade[it->result.grade]++;
            for (auto& [gr, k] : byGrade) rows.emplace_back((de ? "Note " : "Grade ") + juce::String(gr), (double)k, 0.0, juce::String(k));
        } else {
            int bins[5] = { 0, 0, 0, 0, 0 };
            for (double x : pct) bins[juce::jlimit(0, 4, (int)(x / 20.0))]++;
            const char* names[] = { "0-19 %", "20-39 %", "40-59 %", "60-79 %", "80-100 %" };
            for (int b = 4; b >= 0; --b) rows.emplace_back(names[b], (double)bins[b], 0.0, juce::String(bins[b]));
        }
        double mx = 1; for (auto& r : rows) mx = std::max(mx, std::get<1>(r));
        bars(rows, mx, "", blue, blue);
    }

    // loudness against true peak: one dot per student, the target area shaded
    if (!p.meCheck && !p.isDisabled("lufs")) {
        std::vector<std::tuple<double, double, juce::String>> pts;   // the tooltip names the row number of the table (no name: fine in class)
        for (size_t i = 0; i < ready.size(); ++i)
            if (ready[i]->report.integratedLufs > -90 && ready[i]->report.truePeakDbtp > -90)
                pts.emplace_back(ready[i]->report.integratedLufs, ready[i]->report.truePeakDbtp, "#" + juce::String((int)i + 1).paddedLeft('0', 2));
        if (!pts.empty()) {
            h << "<h2>" << L("Lautheit und True Peak", "Loudness and true peak") << "</h2>";
            double x0 = p.targetLufs - 10, x1 = p.targetLufs + 10, y0 = -12, y1 = 3;
            for (auto& [x, y, nm] : pts) { x0 = std::min(x0, std::floor(x) - 1); x1 = std::max(x1, std::ceil(x) + 1); y0 = std::min(y0, std::floor(y) - 1); y1 = std::max(y1, std::ceil(y) + 1); }
            const int W = 640, H = 300, ml = 46, mb = 34;
            auto X = [&](double v) { return ml + (v - x0) / (x1 - x0) * (W - ml - 10); };
            auto Y = [&](double v) { return 10 + (y1 - v) / (y1 - y0) * (H - mb - 10); };
            h << "<svg width=\"" << W << "\" height=\"" << H << "\" role=\"img\">";
            // the area that passes: target +- tolerance, true peak at or below the maximum
            h << "<rect x=\"" << juce::String(X(p.targetLufs - p.passTolLu), 1) << "\" y=\"" << juce::String(Y(p.truePeakMax), 1) << "\" width=\"" << juce::String(X(p.targetLufs + p.passTolLu) - X(p.targetLufs - p.passTolLu), 1)
              << "\" height=\"" << juce::String(Y(y0) - Y(p.truePeakMax), 1) << "\" fill=\"#e8f4ec\"><title>" << L("Zielbereich", "Target area") << "</title></rect>";
            for (int v = (int)std::ceil(x0); v <= (int)x1; v += 2)
                h << "<line x1=\"" << juce::String(X(v), 1) << "\" x2=\"" << juce::String(X(v), 1) << "\" y1=\"10\" y2=\"" << H - mb << "\" stroke=\"#eef0f2\"/><text x=\"" << juce::String(X(v), 1) << "\" y=\"" << H - mb + 16 << "\" font-size=\"11\" text-anchor=\"middle\" fill=\"#55606b\">" << v << "</text>";
            for (int v = (int)std::ceil(y0); v <= (int)y1; v += 3)
                h << "<line x1=\"" << ml << "\" x2=\"" << W - 10 << "\" y1=\"" << juce::String(Y(v), 1) << "\" y2=\"" << juce::String(Y(v), 1) << "\" stroke=\"#eef0f2\"/><text x=\"" << ml - 6 << "\" y=\"" << juce::String(Y(v) + 4, 1) << "\" font-size=\"11\" text-anchor=\"end\" fill=\"#55606b\">" << v << "</text>";
            h << "<text x=\"" << (ml + W) / 2 << "\" y=\"" << H - 4 << "\" font-size=\"12\" text-anchor=\"middle\" fill=\"#55606b\">" << L("Lautheit integriert (LUFS)", "Integrated loudness (LUFS)") << "</text>";
            h << "<text x=\"12\" y=\"" << (H - mb) / 2 << "\" font-size=\"12\" fill=\"#55606b\" transform=\"rotate(-90 12 " << (H - mb) / 2 << ")\" text-anchor=\"middle\">True Peak (dBTP)</text>";
            for (auto& [x, y, nm] : pts) {
                const bool in = std::abs(x - p.targetLufs) <= p.passTolLu && y <= p.truePeakMax;
                h << "<circle cx=\"" << juce::String(X(x), 1) << "\" cy=\"" << juce::String(Y(y), 1) << "\" r=\"5\" fill=\"" << (in ? ok : blue) << "\" stroke=\"#fff\" stroke-width=\"2\"><title>"
                  << esc(nm) << ": " << num(x, de) << " LUFS, " << num(y, de) << " dBTP</title></circle>";
            }
            h << "</svg>\n<div class=\"small muted\">" << L("Grün: im Zielbereich "_u, "Green: in the target area ") << num(p.targetLufs, de, 0) << " &plusmn; " << num(p.passTolLu, de) << " LU, "
              << L("True Peak bis ", "true peak up to ") << num(p.truePeakMax, de) << " dBTP</div>\n";
        }
    }

    // everyone
    h << "<h2>" << L("Alle Abgaben", "All submissions") << "</h2><table><tr><th>#</th><th>" << L("Name", "Name") << "</th><th>QC</th><th style=\"text-align:right\">%</th><th style=\"text-align:right\">"
      << (g.mode == Grading::Mode::Grade ? L("Note", "Grade") : L("Punkte", "Points")) << "</th><th>" << L("Bestanden", "Passed") << "</th><th>" << L("Warnungen / Fehler", "Warnings / fails") << "</th></tr>\n";
    int k = 0;
    for (auto* it : ready) {
        ++k;
        int w = 0, f = 0;
        for (auto& c : it->checks) { if (c.status == Status::Warn) ++w; else if (c.status == Status::Fail) ++f; }
        const bool nc = it->qc() == Verdict::NeedsCorrection;
        h << "<tr><td class=\"n\" style=\"text-align:left\">" << juce::String(k).paddedLeft('0', 2) << "</td><td><span class=\"nm\">" << esc(it->displayName()) << "</span><span class=\"anonym\">" << L("Person ", "Student ") << juce::String(k).paddedLeft('0', 2) << "</span></td>"
          << "<td>" << qcText(it->qc(), de) << "</td><td class=\"n\">" << (nc ? juce::String("-") : num(it->result.percent, de, 0)) << "</td><td class=\"n\">"
          << (nc ? juce::String("-") : g.mode == Grading::Mode::Grade ? juce::String(it->result.grade) : num(it->result.exercisePoints, de)) << "</td><td>"
          << (nc ? juce::String("-") : it->result.passed ? L("ja", "yes") : L("nein", "no")) << "</td><td class=\"n\" style=\"text-align:left\">" << w << " / " << f << "</td></tr>\n";
    }
    h << "</table>\n<div class=\"small muted\" style=\"margin-top:18px\">MARK " << MARK_VERSION_STRING << "</div>\n</body></html>\n";
    return h;
}

// the exercise's name: from Moodle's worksheet ("Grades-<course>-<assignment>-<id>.csv": the prefix and the id go),
// else the preset's
juce::String exerciseName(Library& lib) {
    const Preset& p = lib.presets()[(size_t)lib.presetIndex()];
    juce::String name = lib.hasWorksheet() ? lib.worksheetFile().getFileNameWithoutExtension() : u(p.name);
    for (const char* pre : { "Grades-", "Bewertungen-", "Bewertung-" })
        if (name.startsWithIgnoreCase(pre)) name = name.substring((int)std::strlen(pre));
    if (const int d = name.lastIndexOfChar('-'); d > 0 && name.substring(d + 1).containsOnly("0123456789")) name = name.substring(0, d);
    return name;
}

// The course over several exercises: the students of this list, one column per exercise they had (from the history),
// the result in percent, a correction marked, and the trend from the first to the last. One file, offline.
juce::String courseProgressHtml(Library& lib, const FeedbackInfo& info) {
    const bool de = info.lang == "de";
    auto L = [de](const juce::String& d, const juce::String& e) { return de ? d : e; };
    struct Person { juce::String name; std::vector<HistoryEntry> h; };
    std::vector<Person> people;
    juce::StringArray exercises;   // in the order they were first done
    std::map<juce::String, juce::String> firstDate;
    for (int i = 0; i < lib.size(); ++i) {
        const Item& it = lib.at(i);
        if (historyKey(it).isEmpty()) continue;
        Person p{ it.displayName(), fullHistoryOf(it) };
        if (p.h.empty()) continue;
        for (auto& e : p.h) {
            // dd.mm.yyyy -> yyyymmdd, to sort the exercises by date
            const juce::String d = e.date.fromLastOccurrenceOf(".", false, false) + e.date.fromFirstOccurrenceOf(".", false, false).upToFirstOccurrenceOf(".", false, false) + e.date.upToFirstOccurrenceOf(".", false, false);
            if (!firstDate.count(e.exercise) || d < firstDate[e.exercise]) firstDate[e.exercise] = d;
        }
        people.push_back(std::move(p));
    }
    for (auto& [ex, d] : firstDate) exercises.add(ex);
    std::sort(exercises.begin(), exercises.end(), [&](const juce::String& a, const juce::String& b) { return firstDate[a] < firstDate[b]; });
    std::sort(people.begin(), people.end(), [](const Person& a, const Person& b) { return a.name.compareNatural(b.name) < 0; });

    juce::String h;
    h << "<!DOCTYPE html>\n<html lang=\"" << info.lang << "\"><head><meta charset=\"utf-8\"><title>" << L("Kursverlauf", "Course progress") << "</title>\n<style>\n"
      << "body{font-family:-apple-system,'Helvetica Neue',Arial,sans-serif;color:#1e2124;background:#fff;margin:0;padding:32px 40px}\n"
      << "h1{font-size:22px;margin:0 0 4px}.muted{color:#55606b}.small{font-size:12px}\n"
      << "table{border-collapse:collapse;font-size:13px;margin-top:18px}td,th{border-bottom:1px solid #d0d4d8;padding:6px 10px;text-align:center;white-space:nowrap}"
      << "th{font-weight:600;color:#55606b;font-size:12px}td.nm,th.nm{text-align:left}td.v{font-family:'SF Mono',Menlo,monospace}\n"
      << ".ok{background:#e8f4ec}.mid{background:#fdf1e6}.low{background:#fbe7e5}.corr{color:#c0392b;font-weight:600}\n"
      << ".switch{float:right;font-size:13px}.anon .nm span.n{display:none}.anon .nm span.a{display:inline}.nm span.a{display:none}\n"
      << "@media print{.switch{display:none}body{padding:0}}\n</style></head><body>\n";
    h << "<label class=\"switch\"><input type=\"checkbox\" onchange=\"document.body.classList.toggle('anon',this.checked)\"> " << L("Namen ausblenden"_u, "Hide names") << "</label>\n";
    h << "<h1>" << L("Kursverlauf", "Course progress") << "</h1><div class=\"muted small\">" << esc(info.course) << (info.course.isNotEmpty() ? " &middot; " : "")
      << esc(juce::Time::getCurrentTime().formatted("%d.%m.%Y")) << " &middot; " << L("aus den Moodle-Exporten von MARK", "from MARK's Moodle exports") << "</div>\n";
    if (people.empty() || exercises.isEmpty()) {
        h << "<p class=\"muted\">" << L("Noch kein Verlauf: er entsteht mit jedem Moodle-Export.", "No history yet: it grows with every Moodle export.") << "</p></body></html>\n";
        return h;
    }
    h << "<table><tr><th class=\"nm\">" << L("Name", "Name") << "</th>";
    for (auto& ex : exercises) h << "<th>" << esc(ex) << "</th>";
    h << "<th>" << L("Trend", "Trend") << "</th></tr>\n";
    int k = 0;
    for (const auto& p : people) {
        ++k;
        h << "<tr><td class=\"nm\"><span class=\"n\">" << esc(p.name) << "</span><span class=\"a\">" << L("Person ", "Student ") << juce::String(k).paddedLeft('0', 2) << "</span></td>";
        double first = -1, last = -1;
        for (auto& ex : exercises) {
            const HistoryEntry* e = nullptr;
            for (auto& x : p.h) if (x.exercise == ex) e = &x;
            if (!e) { h << "<td class=\"muted\">-</td>"; continue; }
            juce::String tip = e->qc + (e->result.isNotEmpty() ? " · "_u + e->result : juce::String()) + (e->issues.isEmpty() ? juce::String() : " · "_u + e->issues.joinIntoString(", "));
            if (e->correction) { h << "<td class=\"corr\" title=\"" << esc(tip) << "\">" << L("Korr.", "Corr.") << "</td>"; continue; }
            if (e->percent < 0) { h << "<td title=\"" << esc(tip) << "\">" << esc(e->result.isNotEmpty() ? e->result : juce::String("?")) << "</td>"; continue; }   // an older entry without percent
            const char* cls = e->percent >= 78 ? "ok" : e->percent >= 50 ? "mid" : "low";
            h << "<td class=\"v " << cls << "\" title=\"" << esc(tip) << "\">" << num(e->percent, de, 0) << " %</td>";
            if (first < 0) first = e->percent;
            last = e->percent;
        }
        // the trend: from the first graded exercise to the last one
        juce::String trend = "-";
        if (first >= 0 && last >= 0 && first != last) {
            const double d = last - first;
            trend = juce::String(d > 0 ? "&#8599; +" : "&#8600; ") + num(d, de, 0) + " %";
        } else if (first >= 0) trend = "&#8594;";
        h << "<td>" << trend << "</td></tr>\n";
    }
    h << "</table>\n<div class=\"small muted\" style=\"margin-top:12px\">" << L("Grün ab 78 %, orange ab 50 %, rot darunter; „Korr.“: Korrektur nötig. Mit der Maus über einem Feld: QC, Punkte und was nicht gepasst hat."_u,
                                                                              "Green from 78 %, orange from 50 %, red below; \"Corr.\": needs correction. Point at a cell: QC, points and what went wrong.")
      << "</div>\n<div class=\"small muted\" style=\"margin-top:18px\">MARK " << MARK_VERSION_STRING << "</div>\n</body></html>\n";
    return h;
}

// ---------------------------------------------------------------------------------------------------------------------
MoodleExportResult exportForMoodle(Library& lib, const FeedbackInfo& info, const juce::File& parent) {
    MoodleExportResult r;
    const Preset& p = lib.presets()[(size_t)lib.presetIndex()];
    const SheetLayout layout = activeSheetLayout(SheetKind::Feedback);   // read once for the whole export
    // the folder: "<exercise>_feedback" (a second export the same day: "... 2")
    juce::String name = exerciseName(lib);
    name = name.replaceCharacters("/\\:*?\"<>|", "_________").trim();
    if (name.isEmpty()) name = "Exercise";
    r.folder = parent.getChildFile(name + "_feedback");
    for (int k = 2; r.folder.exists(); ++k) r.folder = parent.getChildFile(name + "_feedback " + juce::String(k));
    r.folder.createDirectory();

    // 1. the feedback files, one folder per student with Moodle's folder name, zipped
    juce::ZipFile::Builder zip;
    juce::OwnedArray<juce::MemoryBlock> keep;   // the builder reads the data when it writes
    juce::StringArray overview;
    overview.add("\"Name\",\"Moodle ID\",\"File\",\"QC\",\"Percent\",\"Grade / points\",\"Passed\",\"Markers\"");
    for (int i = 0; i < lib.size(); ++i) {
        Item& it = lib.at(i);
        ++r.students;
        if (it.state != Item::State::Ready) { ++r.notReady; continue; }
        if (!it.moodle.ok) ++r.withoutMoodle;
        const juce::String folder = it.moodle.ok ? u(it.moodle.prefix) : it.file.getFileNameWithoutExtension() + "_";
        auto add = [&](const juce::String& fileName, const juce::String& text) {
            auto* mb = keep.add(new juce::MemoryBlock(text.toRawUTF8(), text.getNumBytesAsUTF8()));
            zip.addEntry(new juce::MemoryInputStream(*mb, false), 9, folder.trimCharactersAtEnd("/") + "/" + fileName, juce::Time::getCurrentTime());
        };
        for (auto& [fileName, data] : sheetFileData(feedbackFileName(it, info.lang, false, &layout).upToLastOccurrenceOf(".", false, false), feedbackHtml(it, p, info, &layout), layout)) {
            auto* mb = keep.add(new juce::MemoryBlock(data));
            zip.addEntry(new juce::MemoryInputStream(*mb, false), 9, folder.trimCharactersAtEnd("/") + "/" + fileName, juce::Time::getCurrentTime());
        }
        add(markersFileFor(it, juce::File(), &layout).getFileName(), juce::String::fromUTF8(reaperCsv(it.markers, it.tcStart).c_str()));
        // the voice notes at the markers
        for (const auto& m : it.markers) {
            const juce::File nf(u(m.voiceNote));
            if (m.ignored || m.voiceNote.empty() || !nf.existsAsFile()) continue;
            auto* mb = keep.add(new juce::MemoryBlock());
            if (!nf.loadFileAsData(*mb)) continue;
            zip.addEntry(new juce::MemoryInputStream(*mb, false), 0, folder.trimCharactersAtEnd("/") + "/" + voiceNoteName(it, m, layout), juce::Time::getCurrentTime());
        }
        // the student's history: this exercise in short, shown at the next exercise
        {
            HistoryEntry e;
            e.exercise = name;
            e.date = juce::Time::getCurrentTime().formatted("%d.%m.%Y");
            e.qc = qcText(it.qc(), info.lang == "de");
            if (it.qc() != Verdict::NeedsCorrection)
                e.result = p.grading.mode == Grading::Mode::Grade ? (info.lang == "de" ? "Note " : "Grade ") + juce::String(it.result.grade)
                                                                : num(it.result.exercisePoints, info.lang == "de") + (info.lang == "de" ? " von " : " of ") + num(p.grading.pointsMax, info.lang == "de");
            for (const auto& c : it.checks)
                if (c.status == Status::Warn || c.status == Status::Fail)
                    e.issues.addIfNotAlreadyThere(checkText(c, it, p, info.lang == "de").label.upToFirstOccurrenceOf(":", false, false).trim());
            e.correction = it.qc() == Verdict::NeedsCorrection;
            e.percent = e.correction ? -1.0 : it.result.percent;
            recordHistory(it, e);
        }
        int act = 0; for (auto& m : it.markers) if (!m.ignored) ++act;
        const juce::String gradeText = moodleGrade(it, p);
        if (gradeText.isNotEmpty()) ++r.graded;
        auto q = [](const juce::String& s) { return "\"" + s.replace("\"", "\"\"") + "\""; };
        overview.add(q(it.displayName()) + "," + q(u(it.moodle.id)) + "," + q(it.file.getFileName()) + "," + q(juce::String::fromUTF8(verdictText(it.qc()))) + ","
                     + q(juce::String(formatNumber(it.result.percent))) + "," + q(gradeText) + "," + q(it.result.passed ? "yes" : "no") + "," + q(juce::String(act)));

        // 2. the grading worksheet: only the grade and the feedback comment change
        if (lib.hasWorksheet()) {
            auto& w = lib.worksheet();
            const int row = it.moodle.ok ? w.rowFor(it.moodle.id) : -1;
            if (row < 0) ++r.notInWorksheet;
            else {
                w.set(row, w.colGrade, gradeText.toStdString());
                if (w.colFeedback >= 0) w.set(row, w.colFeedback, moodleComment(it, p, info).toStdString());
            }
        }
    }
    {
        juce::FileOutputStream os(r.folder.getChildFile("feedback_files_" + name + ".zip"));
        if (os.openedOk()) { os.setPosition(0); os.truncate(); zip.writeToStream(os, nullptr); }
    }
    if (lib.hasWorksheet()) {
        r.worksheetWritten = r.folder.getChildFile(lib.worksheetFile().getFileName()).replaceWithText(juce::String::fromUTF8(lib.worksheet().text().c_str()), false, false, "\n");
        const double mx = lib.worksheet().maxGrade();
        if (p.grading.mode == Grading::Mode::Points && mx > 0 && std::abs(mx - p.grading.pointsMax) > 0.01)
            r.warning = "Moodle's maximum grade is " + juce::String(formatNumber(mx)) + ", the preset gives " + juce::String(formatNumber(p.grading.pointsMax)) + " points.";
    }
    r.folder.getChildFile(name + "_statistics.html").replaceWithText(statisticsHtml(lib, info, name), false, false, "\n");   // the class report (for Bernd)
    r.folder.getChildFile("course_progress.html").replaceWithText(courseProgressHtml(lib, info), false, false, "\n");   // the course over the exercises (after this one is recorded)
    r.folder.getChildFile(name + "_course_overview.csv").replaceWithText(juce::String(juce::CharPointer_UTF8("\xEF\xBB\xBF")) + overview.joinIntoString("\n") + "\n", false, false, "\n");
    return r;
}

} // namespace mark
