#include "Lang.h"
#include "Feedback.h"
#include "Texts.h"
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
    c.values["first"] = it.moodle.ok && !it.firstName.empty() ? u(it.firstName) : juce::String();
    auto qcCol = [&](Verdict v) { return sheetStatusColour(l, v == Verdict::Approved ? 0 : v == Verdict::ApprovedWithNotes ? 1 : 2); };

    {
        juce::String h;
        // the heading ("Hallo {first},") comes from the layout; here the line under it
        h << "<div class=\"sub\">" << (de ? "hier ist das Feedback zu deiner Abgabe " : "here is the feedback on your submission ") << "<b>" << esc(it.file.getFileName()) << "</b>"
          << (info.course.isNotEmpty() ? " &middot; " + esc(info.course) : juce::String()) << ".</div>";
        c.blocks["greeting"] = h;
    }
    c.blocks["status"] = "<span class=\"pill\" style=\"background:" + qcCol(qc) + "\">" + qcText(qc, de) + "</span>";

    // the result
    {
        juce::String h;
        if (qc != Verdict::NeedsCorrection) {
            h << "<div class=\"result\"><span class=\"big\">";
            if (g.mode == Grading::Mode::Grade) h << (de ? "Note " : "Grade ") << res.grade << " &middot; " << esc(u(de ? res.gradeLabelDe : res.gradeLabelEn));
            else h << num(res.exercisePoints, de) << (de ? " von " : " of ") << num(g.pointsMax, de) << (de ? " Punkten" : " points");
            h << "</span><span class=\"pill\" style=\"background:" << sheetStatusColour(l, res.passed ? 0 : 2) << "\">" << (res.passed ? (de ? "Bestanden" : "Passed") : (de ? "Nicht bestanden" : "Not passed")) << "</span>";
            h << "<span class=\"muted\">" << num(res.percent, de) << " %";
            if (res.latePenaltyPercent > 0) h << (de ? " (Abzug Verspätung "_u : " (late penalty ") << num(res.latePenaltyPercent, de) << " %)";
            h << "</span></div>";
        } else {
            h << "<div class=\"result\"><span class=\"muted\">" << (de ? "Diese Abgabe kann so noch nicht bewertet werden. Bitte korrigiere die Punkte unten und gib neu ab."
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
        if (m.ignored || m.check == "hint") continue;   // hint markers are for the teacher's orientation, not the student's sheet
        const juce::String line = tcOf(m) + esc(markerText(m, de));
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
    c.blocks["reaper"] = "<div class=\"small muted\">" + juce::String(de ? "Die Marker kannst du in REAPER importieren: View &rsaquo; Region/Marker Manager &rsaquo; Import (die CSV-Datei im selben Ordner)."
                                                                         : "You can import the markers in REAPER: View &rsaquo; Region/Marker Manager &rsaquo; Import (the CSV file in the same folder).") + "</div>";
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
MoodleExportResult exportForMoodle(Library& lib, const FeedbackInfo& info, const juce::File& parent) {
    MoodleExportResult r;
    const Preset& p = lib.presets()[(size_t)lib.presetIndex()];
    const SheetLayout layout = activeSheetLayout(SheetKind::Feedback);   // read once for the whole export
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
        for (auto& [fileName, data] : sheetFileData(feedbackFileName(it, info.lang).upToLastOccurrenceOf(".", false, false), feedbackHtml(it, p, info, &layout), layout)) {
            auto* mb = keep.add(new juce::MemoryBlock(data));
            zip.addEntry(new juce::MemoryInputStream(*mb, false), 9, folder.trimCharactersAtEnd("/") + "/" + fileName, juce::Time::getCurrentTime());
        }
        add(markersFileFor(it, juce::File()).getFileName(), juce::String::fromUTF8(reaperCsv(it.markers, it.tcStart).c_str()));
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
    r.folder.getChildFile(name + "_course_overview.csv").replaceWithText(juce::String(juce::CharPointer_UTF8("\xEF\xBB\xBF")) + overview.joinIntoString("\n") + "\n", false, false, "\n");
    return r;
}

} // namespace mark
