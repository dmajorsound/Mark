#include "Lang.h"
#include "Export.h"
#include "Theme.h"

#ifndef MARK_VERSION_STRING
 #define MARK_VERSION_STRING "0.0.0"
#endif

namespace mark {

static juce::String esc(const juce::String& s) {
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace("\"", "&quot;");   // i18n: no
}

static juce::String chipText(Status s) {
    switch (s) { case Status::Pass: return T("Pass"); case Status::Warn: return T("Warn"); case Status::Fail: return T("Fail"); case Status::Info: break; }
    return T("Info");
}

// the report's blocks (the layout in the settings decides which are shown and how they look)
SheetContent reportContent(const Item& it, const Preset& preset, double fps, const SheetLayout& l) {
    SheetContent c;
    c.lang = german() ? "de" : "en";
    c.title = TF("{1} - QC report", it.file.getFileName());
    c.values["file"] = it.file.getFileName();
    c.values["exercise"] = T(juce::String(preset.name));
    auto col = [&](Status st) { return sheetStatusColour(l, st == Status::Pass ? 0 : st == Status::Warn ? 1 : st == Status::Fail ? 2 : 3); };
    auto vcol = [&](Verdict v) { return sheetStatusColour(l, v == Verdict::Approved ? 0 : v == Verdict::ApprovedWithNotes ? 1 : 2); };

    c.blocks["title"] = "<div class=\"sub\">" + esc(T(juce::String(preset.name))) + " &middot; " + esc(it.format)   /* i18n: no */
                      + " &middot; " + esc(juce::String(formatTimecode(it.report.durationSec, fps))) + "</div>";   // i18n: no
    c.blocks["status"] = "QC: <span class=\"pill\" style=\"--c:" + vcol(it.qc()) + "\">" + juce::String::fromUTF8(verdictText(it.qc())) + "</span>"
                       + (it.tcStart > 0 ? " &middot; " + T("start TC") + " <span class=\"mono\">" + esc(juce::String(formatTimecode(it.tcStart, fps))) + "</span>" : juce::String());   // i18n: no
    {
        const Report& r = it.report;
        auto db = [](double v, const char* unit) { return v < -900 ? juce::String("&ndash;") : juce::String(v, 1) + " " + unit; };   // i18n: no
        juce::String h;
        auto item = [&](const char* label, const juce::String& v) { h << "<span class=\"muted\">" << T(label) << "</span><span class=\"mono\">" << v << "</span>"; };
        h << "<div class=\"grid\">";
        // parameters that are not active in the preset are left out
        if (!preset.isDisabled("lufs")) item(N("Integrated"), db(r.integratedLufs, "LUFS"));
        if (!preset.isDisabled("tp")) item(N("True peak"), db(r.truePeakDbtp, "dBTP"));
        if (!preset.isDisabled("lra")) item(N("Loudness range"), juce::String(r.loudnessRangeLu, 1) + " LU");   // i18n: no
        if (!preset.isDisabled("channels")) item(N("Channels"), juce::String(r.channels));
        const bool rate = !preset.isDisabled("rate"), bits = !preset.isDisabled("bits");
        if (rate || bits)
            item(N("Sample rate"), (rate ? juce::String(r.sampleRate / 1000.0, r.sampleRate == 44100.0 ? 1 : 0) + " kHz" : juce::String())   // i18n: no
                                   + (rate && bits ? ", " : "") + (bits ? juce::String(r.bitsPerSample) + " bit" : juce::String()));   // i18n: no
        h << "</div>";
        c.blocks["summary"] = h;
    }
    {
        juce::String h;
        h << "<table><tr><th></th><th>" << T("Check") << "</th><th>" << T("Value") << "</th><th>" << T("Note") << "</th></tr>\n";
        for (const auto& ch : it.checks)
            h << "<tr><td><span class=\"pill\" style=\"--c:" << col(ch.status) << "\">" << chipText(ch.status) << "</span></td><td>"
              << esc(juce::String(ch.label)) << "</td><td class=\"mono\">" << esc(juce::String(ch.value)) << "</td><td class=\"hint\">" << esc(juce::String(ch.hint)) << "</td></tr>\n";
        h << "</table>";
        c.blocks["findings"] = h;
    }
    {
        juce::String h;
        h << "<table><tr><th>#</th><th>" << T("Timecode") << "</th><th>" << T("Note") << "</th><th></th></tr>\n";
        int n = 0, shown = 0;
        for (const auto& m : it.markers) {
            ++n;
            if (m.ignored) continue;
            ++shown;
            h << "<tr><td class=\"mono\">" << n << "</td><td class=\"mono\">" << esc(juce::String(formatTimecode(it.tcStart + m.time, fps)));
            if (m.end > m.time) h << " &ndash; " << esc(juce::String(formatTimecode(it.tcStart + m.end, fps)));   // i18n: no
            h << "</td><td>" << esc(juce::String::fromUTF8(m.text.c_str())) << "</td><td class=\"hint\">" << (m.automatic ? T("auto") : juce::String()) << "</td></tr>\n";
        }
        if (shown == 0) h << "<tr><td colspan=\"4\" class=\"hint\">" << T("No markers.") << "</td></tr>\n";
        h << "</table>";
        c.blocks["markers"] = h;
    }
    if (!it.comment.empty())
        c.blocks["notes"] = "<div class=\"comment\">" + esc(juce::String::fromUTF8(it.comment.c_str())) + "</div>";
    return c;
}

juce::String reportHtml(const Item& it, const Preset& preset, double fps, const SheetLayout* layout) {
    const SheetLayout l = layout ? *layout : activeSheetLayout(SheetKind::Report);
    return renderSheet(l, reportContent(it, preset, fps, l));
}

juce::String qcListCsv(const Item& it, double fps) {
    auto q = [](const juce::String& s) { return "\"" + s.replace("\"", "\"\"") + "\""; };
    juce::StringArray rows;
    rows.add(q("#") + "," + q(T("Timecode in")) + "," + q(T("Timecode out")) + "," + q(T("Status")) + "," + q(T("Finding")) + "," + q(T("Source")));
    int n = 0;
    for (const auto& c : it.checks)
        if (c.status == Status::Warn || c.status == Status::Fail)
            rows.add(q(juce::String(++n)) + "," + q(T("whole file")) + "," + q("") + "," + q(chipText(c.status)) + ","
                     + q(juce::String(c.label) + ": " + juce::String(c.value) + (c.hint.empty() ? juce::String() : " - " + juce::String(c.hint))) + "," + q(T("check")));
    for (const auto& m : it.markers) {
        if (m.ignored) continue;
        rows.add(q(juce::String(++n)) + "," + q(juce::String(formatTimecode(it.tcStart + m.time, fps))) + "," + q(m.end > m.time ? juce::String(formatTimecode(it.tcStart + m.end, fps)) : juce::String()) + ","
                 + q(m.automatic ? chipText(m.status) : T("Note")) + "," + q(juce::String::fromUTF8(m.text.c_str())) + "," + q(T(m.automatic ? "analysis" : "by hand")));
    }
    return juce::String(juce::CharPointer_UTF8("\xEF\xBB\xBF")) + rows.joinIntoString("\n") + "\n";   // i18n: no
}

static juce::String u8(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }

juce::String exportBaseName(const Item& it, const SheetLayout& layout, bool oneFolder) {
    juce::String file = it.file.getFileNameWithoutExtension();
    const juce::String student = (u8(it.lastName) + "_" + u8(it.firstName)).replaceCharacters(" ", "_");
    // all together in one folder: the student in front, so two "Mix.wav" do not land on the same name
    if (oneFolder && it.moodle.ok && !it.lastName.empty() && !file.containsIgnoreCase(u8(it.lastName))) file = student + "_" + file;
    if (it.moodle.ok && file.startsWith(u8(it.moodle.prefix))) file = file.substring(u8(it.moodle.prefix).length());
    const juce::String pattern = layout.fileName.trim().isEmpty() ? SheetLayout().fileName : layout.fileName.trim();
    juce::String n = pattern.replace("{file}", file).replace("{student}", it.moodle.ok ? student : juce::String())
                            .replace("{first}", u8(it.firstName)).replace("{last}", u8(it.lastName))
                            .replace("{date}", juce::Time::getCurrentTime().formatted("%Y-%m-%d"));
    n = n.replaceCharacters("/\\:*?\"<>|", "_________").trim();
    return n.isEmpty() ? file + "_feedback" : n;   // a pattern with nothing left: the standard
}

juce::File qcListFileFor(const Item& it, const juce::File& folder, const SheetLayout* layout) {
    return folder.getChildFile(exportBaseName(it, layout ? *layout : activeSheetLayout(SheetKind::Report)) + "_QC.csv");
}

juce::File markersFileFor(const Item& it, const juce::File& folder, const SheetLayout* layout) {
    return folder.getChildFile(exportBaseName(it, layout ? *layout : activeSheetLayout(SheetKind::Report)) + ".csv");
}
juce::File reportFileFor(const Item& it, const juce::File& folder, const SheetLayout* layout) {
    return folder.getChildFile(exportBaseName(it, layout ? *layout : activeSheetLayout(SheetKind::Report)) + ".html");
}

int exportItems(const std::vector<Item*>& items, const Preset& preset, double fps, ExportWhat what, const juce::File& folder, juce::String& error) {
    int written = 0;
    const SheetLayout layout = activeSheetLayout(SheetKind::Report);
    for (const Item* it : items) {
        if (!it || it->state != Item::State::Ready) continue;
        if (what == ExportWhat::QcList) {
            if (qcListFileFor(*it, folder, &layout).replaceWithText(qcListCsv(*it, fps), false, false, "\n")) ++written;
            else error = TF("Could not write {1}", qcListFileFor(*it, folder, &layout).getFileName());
            continue;
        }
        if (what != ExportWhat::Report) {
            if (markersFileFor(*it, folder, &layout).replaceWithText(juce::String::fromUTF8(reaperCsv(it->markers, it->tcStart).c_str()), false, false, "\n")) ++written;
            else error = TF("Could not write {1}", markersFileFor(*it, folder, &layout).getFileName());
        }
        if (what != ExportWhat::Markers) {
            written += writeSheetFiles(reportFileFor(*it, folder, &layout), reportHtml(*it, preset, fps, &layout), layout, error);
        }
    }
    return written;
}

} // namespace mark
