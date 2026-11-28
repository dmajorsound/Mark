#include "Export.h"
#include "Theme.h"

#ifndef MARK_VERSION_STRING
 #define MARK_VERSION_STRING "0.0.0"
#endif

namespace mark {

static juce::String esc(const juce::String& s) {
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace("\"", "&quot;");
}

static const char* chipColour(Status s) {
    switch (s) { case Status::Pass: return "#2f7a43"; case Status::Warn: return "#c96f2e"; case Status::Fail: return "#b3372e"; case Status::Info: break; }
    return "#6b7d8f";
}
static const char* chipText(Status s) {
    switch (s) { case Status::Pass: return "Pass"; case Status::Warn: return "Warn"; case Status::Fail: return "Fail"; case Status::Info: break; }
    return "Info";
}
static const char* verdictColourHex(Verdict v) {
    switch (v) { case Verdict::Approved: return "#2f7a43"; case Verdict::ApprovedWithNotes: return "#c96f2e"; case Verdict::NeedsCorrection: break; }
    return "#b3372e";
}

juce::String reportHtml(const Item& it, const Preset& preset, double fps) {
    juce::String h;
    h << "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">\n<title>" << esc(it.file.getFileName()) << " - MARK report</title>\n"
      << "<style>\n"
         "body{font:14px Mulish,-apple-system,'Segoe UI',Helvetica,Arial,sans-serif;color:#1e2124;background:#fff;margin:0;padding:40px 48px;max-width:900px}\n"
         "h1{font-size:20px;font-weight:600;margin:0 0 4px}\n"
         ".sub{color:#596067;margin:0 0 18px}\n"
         ".pill{display:inline-block;color:#fff;border-radius:999px;padding:2px 12px;font-size:12px;font-weight:600}\n"
         "table{border-collapse:collapse;width:100%;margin:10px 0 26px}\n"
         "td,th{text-align:left;padding:7px 8px;border-bottom:1px solid #e3e6e9;vertical-align:top}\n"
         "th{font-size:12px;color:#596067;font-weight:600}\n"
         ".mono{font-family:'Red Hat Mono',Menlo,Consolas,monospace;font-size:13px}\n"
         ".hint{color:#596067}\n"
         "h2{font-size:15px;font-weight:600;margin:24px 0 0}\n"
         "footer{color:#8a9097;font-size:12px;margin-top:30px}\n"
         "</style></head><body>\n";
    h << "<h1>" << esc(it.file.getFileName()) << "</h1>\n";
    h << "<p class=\"sub\">" << esc(juce::String(preset.name)) << " &middot; " << esc(it.format) << " &middot; "
      << esc(juce::String(formatTimecode(it.report.durationSec, fps))) << "</p>\n";
    h << "<p>QC: <span class=\"pill\" style=\"background:" << verdictColourHex(it.qc()) << "\">" << verdictText(it.qc()) << "</span>"
      << (it.tcStart > 0 ? " &middot; start TC " + esc(juce::String(formatTimecode(it.tcStart, fps))) : juce::String()) << "</p>\n";

    h << "<h2>Findings</h2>\n<table><tr><th></th><th>Check</th><th>Value</th><th>Note</th></tr>\n";
    for (const auto& c : it.checks)
        h << "<tr><td><span class=\"pill\" style=\"background:" << chipColour(c.status) << "\">" << chipText(c.status) << "</span></td><td>"
          << esc(juce::String(c.label)) << "</td><td class=\"mono\">" << esc(juce::String(c.value)) << "</td><td class=\"hint\">" << esc(juce::String(c.hint)) << "</td></tr>\n";
    h << "</table>\n";

    h << "<h2>Markers</h2>\n<table><tr><th>#</th><th>Timecode</th><th>Note</th><th></th></tr>\n";
    int n = 0, shown = 0;
    for (const auto& m : it.markers) {
        ++n;
        if (m.ignored) continue;
        ++shown;
        h << "<tr><td class=\"mono\">" << n << "</td><td class=\"mono\">" << esc(juce::String(formatTimecode(it.tcStart + m.time, fps)));
        if (m.end > m.time) h << " &ndash; " << esc(juce::String(formatTimecode(it.tcStart + m.end, fps)));
        h << "</td><td>" << esc(juce::String::fromUTF8(m.text.c_str())) << "</td><td class=\"hint\">" << (m.automatic ? "auto" : "") << "</td></tr>\n";
    }
    if (shown == 0) h << "<tr><td colspan=\"4\" class=\"hint\">No markers.</td></tr>\n";
    h << "</table>\n";
    h << "<footer>MARK " << MARK_VERSION_STRING << " &middot; " << juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M") << " &middot; dmajorsound.com</footer>\n";
    h << "</body></html>\n";
    return h;
}

juce::String qcListCsv(const Item& it, double fps) {
    auto q = [](const juce::String& s) { return "\"" + s.replace("\"", "\"\"") + "\""; };
    juce::StringArray rows;
    rows.add("\"#\",\"Timecode in\",\"Timecode out\",\"Status\",\"Finding\",\"Source\"");
    int n = 0;
    for (const auto& c : it.checks)
        if (c.status == Status::Warn || c.status == Status::Fail)
            rows.add(q(juce::String(++n)) + "," + q("whole file") + "," + q("") + "," + q(chipText(c.status)) + ","
                     + q(juce::String(c.label) + ": " + juce::String(c.value) + (c.hint.empty() ? juce::String() : " - " + juce::String(c.hint))) + "," + q("check"));
    for (const auto& m : it.markers) {
        if (m.ignored) continue;
        rows.add(q(juce::String(++n)) + "," + q(juce::String(formatTimecode(it.tcStart + m.time, fps))) + "," + q(m.end > m.time ? juce::String(formatTimecode(it.tcStart + m.end, fps)) : juce::String()) + ","
                 + q(m.automatic ? chipText(m.status) : "Note") + "," + q(juce::String::fromUTF8(m.text.c_str())) + "," + q(m.automatic ? "analysis" : "by hand"));
    }
    return juce::String(juce::CharPointer_UTF8("\xEF\xBB\xBF")) + rows.joinIntoString("\n") + "\n";
}

juce::File qcListFileFor(const Item& it, const juce::File& folder) {
    return folder.getChildFile(it.file.getFileNameWithoutExtension() + "_MARK_QC.csv");
}

juce::File markersFileFor(const Item& it, const juce::File& folder) {
    return folder.getChildFile(it.file.getFileNameWithoutExtension() + "_MARK_markers.csv");
}
juce::File reportFileFor(const Item& it, const juce::File& folder) {
    return folder.getChildFile(it.file.getFileNameWithoutExtension() + "_MARK_report.html");
}

int exportItems(const std::vector<Item*>& items, const Preset& preset, double fps, ExportWhat what, const juce::File& folder, juce::String& error) {
    int written = 0;
    for (const Item* it : items) {
        if (!it || it->state != Item::State::Ready) continue;
        if (what == ExportWhat::QcList) {
            if (qcListFileFor(*it, folder).replaceWithText(qcListCsv(*it, fps), false, false, "\n")) ++written;
            else error = "Could not write " + qcListFileFor(*it, folder).getFileName();
            continue;
        }
        if (what != ExportWhat::Report) {
            if (markersFileFor(*it, folder).replaceWithText(juce::String::fromUTF8(reaperCsv(it->markers, it->tcStart).c_str()), false, false, "\n")) ++written;
            else error = "Could not write " + markersFileFor(*it, folder).getFileName();
        }
        if (what != ExportWhat::Markers) {
            if (reportFileFor(*it, folder).replaceWithText(reportHtml(*it, preset, fps), false, false, "\n")) ++written;
            else error = "Could not write " + reportFileFor(*it, folder).getFileName();
        }
    }
    return written;
}

} // namespace mark
