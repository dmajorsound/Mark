#include "Feedback.h"
#include <cstring>
#include "Export.h"
#include "Theme.h"
#include <cmath>

#ifndef MARK_VERSION_STRING
 #define MARK_VERSION_STRING "0.0.0"
#endif

namespace mark {

static juce::String u(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }
static juce::String esc(const juce::String& s) {
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace("\"", "&quot;");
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

static const char* qcHex(Verdict v) {
    switch (v) { case Verdict::Approved: return "#2f7a43"; case Verdict::ApprovedWithNotes: return "#c96f2e"; case Verdict::NeedsCorrection: break; }
    return "#b3372e";
}
static juce::String qcText(Verdict v, bool de) {
    switch (v) {
        case Verdict::Approved: return de ? "Freigegeben" : "Approved";
        case Verdict::ApprovedWithNotes: return de ? "Freigegeben mit Anmerkungen" : "Approved with notes";
        case Verdict::NeedsCorrection: break;
    }
    return de ? "Bitte korrigieren" : "Please correct";
}

// "<the submitted file's name>_feedback.html" (Bernd's wish, 2026-12-07); in a Moodle folder the name has
// Moodle's own prefix already taken off (that is the folder's name)
juce::String feedbackFileName(const Item& it, const juce::String&, bool oneFolder) {
    juce::String n = it.file.getFileNameWithoutExtension();
    // all sheets in one folder: the student in front, so two "Mix.wav" do not land on the same name
    if (oneFolder && it.moodle.ok && !it.lastName.empty() && !n.containsIgnoreCase(u(it.lastName)))
        n = (u(it.lastName) + "_" + u(it.firstName)).replaceCharacters(" ", "_") + "_" + n;
    if (it.moodle.ok && n.startsWith(u(it.moodle.prefix))) n = n.substring(u(it.moodle.prefix).length());
    n = n.replaceCharacters("/\\:", "___");
    return n + "_feedback.html";
}

juce::String feedbackHtml(const Item& it, const Preset& p, const FeedbackInfo& info) {
    const bool de = info.lang == "de";
    const Verdict qc = it.qc();
    const Result& res = it.result;
    const Grading& g = p.grading;
    juce::String h;
    h << "<!DOCTYPE html>\n<html lang=\"" << (de ? "de" : "en") << "\"><head><meta charset=\"utf-8\">\n<title>Feedback - " << esc(it.displayName()) << "</title>\n<style>\n"
         "body{font:15px/1.5 Mulish,-apple-system,'Segoe UI',Helvetica,Arial,sans-serif;color:#1e2124;background:#fff;margin:0;padding:44px 52px;max-width:860px}\n"
         "h1{font-size:22px;font-weight:600;margin:0 0 6px}\n"
         "h2{font-size:15px;font-weight:600;margin:28px 0 8px}\n"
         ".sub{color:#596067;margin:0 0 20px}\n"
         ".pill{display:inline-block;color:#fff;border-radius:999px;padding:3px 14px;font-size:13px;font-weight:600}\n"
         ".result{border:1px solid #d5d9dd;border-radius:10px;padding:14px 18px;margin:18px 0;display:flex;align-items:center;gap:18px;flex-wrap:wrap}\n"
         ".big{font-size:22px;font-weight:600}\n"
         ".muted{color:#596067}\n"
         "ul{margin:0;padding-left:0;list-style:none}\n"
         "li{padding:7px 0;border-bottom:1px solid #eceef0}\n"
         ".tc{font-family:'Red Hat Mono',Menlo,Consolas,monospace;font-size:13px;color:#596067;margin-right:10px}\n"
         ".comment{white-space:pre-wrap;border-left:3px solid #8cc8f2;padding:4px 0 4px 14px}\n"
         "table{border-collapse:collapse;width:100%}td,th{text-align:left;padding:7px 8px;border-bottom:1px solid #eceef0}th{font-size:12px;color:#596067;font-weight:600}\n"
         "td.n{text-align:right;font-family:'Red Hat Mono',Menlo,Consolas,monospace}\n"
         "footer{color:#8a9097;font-size:12px;margin-top:34px}\n"
         "@media print{body{padding:18px}}\n"
         "</style></head><body>\n";
    const juce::String first = it.moodle.ok && !it.firstName.empty() ? u(it.firstName) : juce::String();
    h << "<h1>" << (de ? "Hallo" : "Hi") << (first.isNotEmpty() ? " " + esc(first) : juce::String()) << ",</h1>\n";
    h << "<p class=\"sub\">" << (de ? "hier ist das Feedback zu deiner Abgabe " : "here is the feedback on your submission ") << "<b>" << esc(it.file.getFileName()) << "</b>"
      << (info.course.isNotEmpty() ? " &middot; " + esc(info.course) : juce::String()) << ".</p>\n";
    h << "<p><span class=\"pill\" style=\"background:" << qcHex(qc) << "\">" << qcText(qc, de) << "</span></p>\n";

    // the result
    if (qc != Verdict::NeedsCorrection) {
        h << "<div class=\"result\"><span class=\"big\">";
        if (g.mode == Grading::Mode::Grade) h << (de ? "Note " : "Grade ") << res.grade << " &middot; " << esc(u(de ? res.gradeLabelDe : res.gradeLabelEn));
        else h << num(res.exercisePoints, de) << (de ? " von " : " of ") << num(g.pointsMax, de) << (de ? " Punkten" : " points");
        h << "</span><span class=\"pill\" style=\"background:" << (res.passed ? "#2f7a43" : "#b3372e") << "\">" << (res.passed ? (de ? "Bestanden" : "Passed") : (de ? "Nicht bestanden" : "Not passed")) << "</span>";
        h << "<span class=\"muted\">" << num(res.percent, de) << " %";
        if (res.latePenaltyPercent > 0) h << (de ? " (Abzug Verspätung "_u : " (late penalty ") << num(res.latePenaltyPercent, de) << " %)";
        h << "</span></div>\n";
    } else {
        h << "<div class=\"result\"><span class=\"muted\">" << (de ? "Diese Abgabe kann so noch nicht bewertet werden. Bitte korrigiere die Punkte unten und gib neu ab."
                                                            : "This submission cannot be graded yet. Please fix the points below and hand it in again.") << "</span></div>\n";
    }

    // Bernd's comment
    if (!it.comment.empty())
        h << "<h2>" << (de ? "Kommentar" : "Comment") << "</h2>\n<div class=\"comment\">" << esc(u(it.comment)) << "</div>\n";

    // what to fix, what to listen to, tips, what is fine
    auto listSection = [&](const juce::String& title, const juce::StringArray& lines) {
        if (lines.isEmpty()) return;
        h << "<h2>" << title << "</h2>\n<ul>\n";
        for (auto& l : lines) h << "<li>" << l << "</li>\n";
        h << "</ul>\n";
    };
    juce::StringArray fix, listen, tips, fine;
    for (const auto& c : it.checks) {
        const auto t = checkText(c, it, p, de);
        if (c.status == Status::Fail) fix.add(esc(t.label) + (t.hint.isNotEmpty() ? " <span class=\"muted\">&middot; " + esc(t.hint) + "</span>" : juce::String()));
        else if (c.status == Status::Warn) listen.add(esc(t.label) + (t.hint.isNotEmpty() ? " <span class=\"muted\">&middot; " + esc(t.hint) + "</span>" : juce::String()));
        else if (c.status == Status::Pass) fine.add(esc(t.label));
    }
    for (const auto& m : it.markers) {
        if (m.ignored) continue;
        juce::String tc = "<span class=\"tc\">" + esc(juce::String(formatTimecode(it.tcStart + m.time, info.fps)));
        if (m.end > m.time) tc << " &ndash; " << esc(juce::String(formatTimecode(it.tcStart + m.end, info.fps)));
        tc << "</span>";
        const juce::String line = tc + esc(markerText(m, de));
        if (!m.automatic) tips.add(line);
        else if (m.status == Status::Fail) fix.add(line);
        else listen.add(line);
    }
    listSection(de ? "Korrigieren" : "To fix", fix);
    listSection(de ? "Anhören"_u : "Listen again", listen);
    listSection(de ? "Tipps" : "Tips", tips);
    if (!fine.isEmpty()) h << "<h2>" << (de ? "Passt" : "Fine") << "</h2>\n<p class=\"muted\">" << fine.joinIntoString(" &middot; ") << "</p>\n";

    // the criteria
    if (qc != Verdict::NeedsCorrection && !g.criteria.empty()) {
        h << "<h2>" << (de ? "Kriterien" : "Criteria") << "</h2>\n<table><tr><th>" << (de ? "Kriterium" : "Criterion") << "</th><th style=\"text-align:right\">" << (de ? "Punkte" : "Points") << "</th></tr>\n";
        for (size_t i = 0; i < g.criteria.size() && i < res.points.size(); ++i)
            h << "<tr><td>" << esc(criterionName(g.criteria[i].name, de)) << "</td><td class=\"n\">" << num(res.points[i], de) << " / " << num(g.criteria[i].maxPoints, de) << "</td></tr>\n";
        h << "<tr><td><b>" << (de ? "Gesamt" : "Total") << "</b></td><td class=\"n\"><b>" << num(res.total, de) << " / " << num(res.totalMax, de) << "</b></td></tr>\n</table>\n";
    }
    h << "<p style=\"margin-top:22px\">" << (de ? "Die Marker kannst du in REAPER importieren: View &rsaquo; Region/Marker Manager &rsaquo; Import (die CSV-Datei im selben Ordner)."
                                               : "You can import the markers in REAPER: View &rsaquo; Region/Marker Manager &rsaquo; Import (the CSV file in the same folder).") << "</p>\n";
    // only when it was written (Bernd's wish: no program name in the student's sheet)
    h << "<footer>" << juce::Time::getCurrentTime().formatted("%d.%m.%Y, %H:%M") << "</footer>\n</body></html>\n";
    return h;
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
MoodleExportResult exportForMoodle(Library& lib, const FeedbackInfo& info, const juce::File& parent) {
    MoodleExportResult r;
    const Preset& p = lib.presets()[(size_t)lib.presetIndex()];
    // the exercise's name: from Moodle's worksheet ("Grades-<course>-<assignment>-<id>.csv": the prefix and the id go),
    // else the preset's. The folder: "<exercise>_feedback" (a second export the same day: "... 2")
    juce::String name = lib.hasWorksheet() ? lib.worksheetFile().getFileNameWithoutExtension() : u(p.name);
    for (const char* pre : { "Grades-", "Bewertungen-", "Bewertung-" })
        if (name.startsWithIgnoreCase(pre)) name = name.substring((int)std::strlen(pre));
    if (const int d = name.lastIndexOfChar('-'); d > 0 && name.substring(d + 1).containsOnly("0123456789")) name = name.substring(0, d);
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
        add(feedbackFileName(it, info.lang), feedbackHtml(it, p, info));
        add(markersFileFor(it, juce::File()).getFileName(), juce::String::fromUTF8(reaperCsv(it.markers, it.tcStart).c_str()));
        int act = 0; for (auto& m : it.markers) if (!m.ignored) ++act;
        const juce::String gradeText = moodleGrade(it, p);
        if (gradeText.isNotEmpty()) ++r.graded;
        auto q = [](const juce::String& s) { return "\"" + s.replace("\"", "\"\"") + "\""; };
        overview.add(q(it.displayName()) + "," + q(u(it.moodle.id)) + "," + q(it.file.getFileName()) + "," + q(verdictText(it.qc())) + ","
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
    r.folder.getChildFile(name + "_course_overview.csv").replaceWithText(juce::String(juce::CharPointer_UTF8("\xEF\xBB\xBF")) + overview.joinIntoString("\n") + "\n", false, false, "\n");
    return r;
}

} // namespace mark
