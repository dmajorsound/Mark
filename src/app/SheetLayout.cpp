#include "SheetLayout.h"
#include "Lang.h"
#include "Pdf.h"
#include "Library.h"
#include "MarkData.h"

namespace mark {

// ---- the blocks ----

const std::vector<SheetBlockInfo>& sheetBlocks(SheetKind k) {
    static const std::vector<SheetBlockInfo> feedback = {
        { "header",   N("Header"),            N("Logo and header text") },
        { "greeting", N("Greeting"),          N("\"Hi Lena,\" and the submission's name") },
        { "status",   N("QC result"),         N("Approved / notes / needs correction") },
        { "result",   N("Grade"),             N("Grade or points, passed, percent") },
        { "comment",  N("Your comment"),      N("The feedback text") },
        { "fix",      N("To fix"),            N("Fails and fault markers") },
        { "listen",   N("Listen again"),      N("Warnings and note markers") },
        { "tips",     N("Tips"),              N("Your own markers") },
        { "fine",     N("Fine"),              N("What passed") },
        { "criteria", N("Criteria"),          N("Points per criterion") },
        { "reaper",   N("REAPER hint"),       N("How to import the markers") },
        { "footer",   N("Footer"),            N("Footer text") },
    };
    static const std::vector<SheetBlockInfo> report = {
        { "header",   N("Header"),            N("Logo and header text") },
        { "title",    N("File"),              N("File name, preset, format, length") },
        { "status",   N("QC result"),         N("Verdict and start timecode") },
        { "summary",  N("Summary"),           N("Loudness, true peak, LRA, channels") },
        { "findings", N("Findings"),          N("Every check with value and note") },
        { "markers",  N("Markers"),           N("Timecode list of the markers") },
        { "notes",    N("Notes"),             N("Your comment") },
        { "footer",   N("Footer"),            N("Footer text") },
    };
    return k == SheetKind::Feedback ? feedback : report;
}

juce::String sheetBlockName(SheetKind k, const juce::String& id) {
    for (auto& b : sheetBlocks(k)) if (id == b.id) return b.name;
    return id;
}

SheetLayout defaultSheetLayout(SheetKind k) {
    SheetLayout l;
    l.kind = k;
    for (auto& b : sheetBlocks(k)) l.blocks.push_back({ b.id, true, false });
    if (k == SheetKind::Feedback) {
        for (auto& b : l.blocks) if (b.id == "header") b.on = false;   // as before: no header until there is a logo
        l.footerText = "{date}, {time}";
    } else {
        l.sizeTitle = 20.0; l.sizeBody = 13.0;
        for (auto& b : l.blocks) if (b.id == "header" || b.id == "notes") b.on = false;
        l.footerText = "{date} {time}";
    }
    return l;
}

// ---- JSON ----

juce::var sheetLayoutToVar(const SheetLayout& l) {
    auto* o = new juce::DynamicObject();
    o->setProperty("name", l.name);
    o->setProperty("kind", l.kind == SheetKind::Feedback ? "feedback" : "report");
    juce::Array<juce::var> bl;
    for (auto& b : l.blocks) {
        auto* x = new juce::DynamicObject();
        x->setProperty("id", b.id); x->setProperty("on", b.on); x->setProperty("half", b.half);
        bl.add(juce::var(x));
    }
    o->setProperty("blocks", bl);
    o->setProperty("fontHeading", l.fontHeading); o->setProperty("fontBody", l.fontBody); o->setProperty("fontMono", l.fontMono);
    o->setProperty("sizeTitle", l.sizeTitle); o->setProperty("sizeHeading", l.sizeHeading); o->setProperty("sizeBody", l.sizeBody); o->setProperty("sizeSmall", l.sizeSmall);
    o->setProperty("colAccent", l.colAccent); o->setProperty("colText", l.colText); o->setProperty("colMuted", l.colMuted);
    o->setProperty("colLine", l.colLine); o->setProperty("colBackground", l.colBackground);
    o->setProperty("colPass", l.colPass); o->setProperty("colWarn", l.colWarn); o->setProperty("colFail", l.colFail); o->setProperty("colInfo", l.colInfo);
    o->setProperty("logoPath", l.logoPath); o->setProperty("logoAlign", l.logoAlign); o->setProperty("logoHeightMm", l.logoHeightMm);
    o->setProperty("headerText", l.headerText); o->setProperty("footerText", l.footerText);
    o->setProperty("paper", l.paper); o->setProperty("marginMm", l.marginMm);
    o->setProperty("writeHtml", l.writeHtml); o->setProperty("writePdf", l.writePdf);
    return juce::var(o);
}

SheetLayout sheetLayoutFromVar(const juce::var& v) {
    const SheetKind k = v["kind"].toString() == "report" ? SheetKind::Report : SheetKind::Feedback;
    SheetLayout l = defaultSheetLayout(k);
    auto str = [&](const char* key, juce::String& dst) { if (v.hasProperty(key)) dst = v[key].toString(); };
    auto dbl = [&](const char* key, double& dst, double lo, double hi) { if (v.hasProperty(key)) dst = juce::jlimit(lo, hi, (double)v[key]); };
    auto bol = [&](const char* key, bool& dst) { if (v.hasProperty(key)) dst = (bool)v[key]; };
    str("name", l.name);
    if (auto* arr = v["blocks"].getArray()) {
        // the saved order; blocks MARK knows but the file lacks (a newer version) go to the end, switched off
        std::vector<SheetBlock> bl;
        for (auto& x : *arr) {
            const juce::String id = x["id"].toString();
            bool known = false;
            for (auto& b : sheetBlocks(k)) if (id == b.id) known = true;
            if (known) bl.push_back({ id, (bool)x["on"], (bool)x["half"] });
        }
        for (auto& b : sheetBlocks(k)) {
            bool there = false;
            for (auto& x : bl) if (x.id == b.id) there = true;
            if (!there) bl.push_back({ b.id, false, false });
        }
        l.blocks = bl;
    }
    str("fontHeading", l.fontHeading); str("fontBody", l.fontBody); str("fontMono", l.fontMono);
    dbl("sizeTitle", l.sizeTitle, 8, 48); dbl("sizeHeading", l.sizeHeading, 6, 36); dbl("sizeBody", l.sizeBody, 6, 24); dbl("sizeSmall", l.sizeSmall, 5, 20);
    str("colAccent", l.colAccent); str("colText", l.colText); str("colMuted", l.colMuted); str("colLine", l.colLine); str("colBackground", l.colBackground);
    str("colPass", l.colPass); str("colWarn", l.colWarn); str("colFail", l.colFail); str("colInfo", l.colInfo);
    str("logoPath", l.logoPath);
    if (v.hasProperty("logoAlign")) l.logoAlign = juce::jlimit(0, 2, (int)v["logoAlign"]);
    dbl("logoHeightMm", l.logoHeightMm, 4, 60);
    str("headerText", l.headerText); str("footerText", l.footerText);
    if (v.hasProperty("paper")) l.paper = juce::jlimit(0, 1, (int)v["paper"]);
    dbl("marginMm", l.marginMm, 5, 40);
    bol("writeHtml", l.writeHtml); bol("writePdf", l.writePdf);
    if (!l.writeHtml && !l.writePdf) l.writeHtml = true;
    return l;
}

// ---- templates ----

static juce::File templatesFile() { return appDataFolder().getChildFile("sheet_layouts.json"); }

const SheetLayout& SheetTemplates::active(SheetKind k) const {
    const juce::String want = k == SheetKind::Feedback ? activeFeedback : activeReport;
    for (auto& l : layouts) if (l.kind == k && l.name == want) return l;
    for (auto& l : layouts) if (l.kind == k) return l;
    static const SheetLayout f = defaultSheetLayout(SheetKind::Feedback), r = defaultSheetLayout(SheetKind::Report);
    return k == SheetKind::Feedback ? f : r;
}

SheetLayout* SheetTemplates::find(SheetKind k, const juce::String& name) {
    for (auto& l : layouts) if (l.kind == k && l.name == name) return &l;
    return nullptr;
}

juce::StringArray SheetTemplates::names(SheetKind k) const {
    juce::StringArray n;
    for (auto& l : layouts) if (l.kind == k) n.add(l.name);
    return n;
}

SheetTemplates loadSheetTemplates() {
    SheetTemplates t;
    const juce::var v = juce::JSON::parse(templatesFile());
    if (auto* arr = v["layouts"].getArray())
        for (auto& x : *arr) t.layouts.push_back(sheetLayoutFromVar(x));
    if (v.hasProperty("activeFeedback")) t.activeFeedback = v["activeFeedback"].toString();
    if (v.hasProperty("activeReport")) t.activeReport = v["activeReport"].toString();
    // there is always a "Standard" of each kind
    for (SheetKind k : { SheetKind::Feedback, SheetKind::Report })
        if (t.names(k).isEmpty()) t.layouts.push_back(defaultSheetLayout(k));
    return t;
}

void saveSheetTemplates(const SheetTemplates& t) {
    auto* o = new juce::DynamicObject();
    juce::Array<juce::var> arr;
    for (auto& l : t.layouts) arr.add(sheetLayoutToVar(l));
    o->setProperty("layouts", arr);
    o->setProperty("activeFeedback", t.activeFeedback);
    o->setProperty("activeReport", t.activeReport);
    templatesFile().getParentDirectory().createDirectory();
    templatesFile().replaceWithText(juce::JSON::toString(juce::var(o)));
}

SheetLayout activeSheetLayout(SheetKind k) { return loadSheetTemplates().active(k); }

// ---- the page ----

static juce::String esc(const juce::String& s) {
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace("\"", "&quot;");
}

// a font name as a CSS family list, with fallbacks for when the font is missing
static juce::String family(const juce::String& name, bool mono) {
    const juce::String fb = mono ? "Menlo,Consolas,monospace" : "-apple-system,'Segoe UI',Helvetica,Arial,sans-serif";
    return name.isEmpty() ? fb : "'" + name.replace("'", "") + "'," + fb;
}

// only #rgb / #rrggbb gets into the CSS
static juce::String colour(const juce::String& c, const char* fallback) {
    const juce::String t = c.trim();
    if (t.startsWithChar('#') && (t.length() == 4 || t.length() == 7) && t.substring(1).containsOnly("0123456789abcdefABCDEF")) return t;
    return fallback;
}

juce::String sheetStatusColour(const SheetLayout& l, int status) {
    switch (status) {
        case 0: return colour(l.colPass, "#2f7a43");
        case 1: return colour(l.colWarn, "#b8741a");
        case 2: return colour(l.colFail, "#b3372e");
        default: return colour(l.colInfo, "#5c6670");
    }
}

static juce::String fill(const juce::String& text, const SheetContent& c) {
    juce::String t = text;
    const auto now = juce::Time::getCurrentTime();
    t = t.replace("{date}", now.formatted("%d.%m.%Y")).replace("{time}", now.formatted("%H:%M"));
    for (auto& [k, v] : c.values) t = t.replace("{" + k + "}", v);
    return t;
}

// the logo as a data URL, so the sheet is one self-contained file
static juce::String logoUrl(const juce::String& path) {
    const juce::File f(path);
    if (path.isEmpty() || !f.existsAsFile() || f.getSize() > 4 * 1024 * 1024) return {};
    juce::MemoryBlock mb;
    if (!f.loadFileAsData(mb)) return {};
    const juce::String ext = f.getFileExtension().toLowerCase();
    const juce::String mime = ext == ".svg" ? "image/svg+xml" : ext == ".png" ? "image/png" : (ext == ".jpg" || ext == ".jpeg") ? "image/jpeg" : juce::String();
    if (mime.isEmpty()) return {};
    return "data:" + mime + ";base64," + juce::Base64::toBase64(mb.getData(), mb.getSize());   // standard Base64 (MemoryBlock::toBase64Encoding is JUCE's own format)
}

// MARK's own fonts (Mulish, Red Hat Mono) travel inside the sheet when the layout uses them, so the HTML and the
// PDF show them on any computer. Other fonts: the PDF embeds them, an HTML file needs them installed.
static juce::String builtInFontFaces(const SheetLayout& l) {
    auto uses = [&](const char* n) { return l.fontHeading == n || l.fontBody == n || l.fontMono == n; };
    auto face = [](const char* family, int weight, const char* data, int size) {
        return juce::String("@font-face{font-family:'") + family + "';font-weight:" + juce::String(weight)
             + ";src:url(data:font/ttf;base64," + juce::Base64::toBase64(data, (size_t)size) + ") format('truetype')}\n";
    };
    juce::String css;
    if (uses("Mulish")) css << face("Mulish", 400, MarkData::Mulish400_ttf, MarkData::Mulish400_ttfSize) << face("Mulish", 600, MarkData::Mulish600_ttf, MarkData::Mulish600_ttfSize);
    if (uses("Red Hat Mono")) css << face("Red Hat Mono", 400, MarkData::RedHatMono400_ttf, MarkData::RedHatMono400_ttfSize) << face("Red Hat Mono", 600, MarkData::RedHatMono500_ttf, MarkData::RedHatMono500_ttfSize);
    return css;
}

juce::String renderSheet(const SheetLayout& l, const SheetContent& c) {
    const juce::String pt = "pt";
    auto sz = [&](double v) { return juce::String(v, 1) + pt; };
    const juce::String paper = l.paper == 1 ? "letter" : "A4";
    const juce::String m = juce::String(l.marginMm, 1) + "mm";
    juce::String h;
    h << "<!DOCTYPE html>\n<html lang=\"" << c.lang << "\"><head><meta charset=\"utf-8\">\n<title>" << esc(c.title) << "</title>\n<style>\n"
      << builtInFontFaces(l)
      << "@page{size:" << paper << ";margin:" << m << "}\n"
      << ":root{--accent:" << colour(l.colAccent, "#8cc8f2") << ";--text:" << colour(l.colText, "#1e2124") << ";--muted:" << colour(l.colMuted, "#596067")
      << ";--line:" << colour(l.colLine, "#e3e6e9") << ";--bg:" << colour(l.colBackground, "#ffffff") << "}\n"
      << "html{background:var(--bg)}\n"
      << "body{font-family:" << family(l.fontBody, false) << ";font-size:" << sz(l.sizeBody) << ";line-height:1.5;color:var(--text);background:var(--bg);margin:0 auto;padding:" << m
      << ";max-width:" << (l.paper == 1 ? "216mm" : "210mm") << ";box-sizing:border-box;-webkit-print-color-adjust:exact;print-color-adjust:exact}\n"
      << "@media print{body{padding:0;max-width:none}}\n"
      << "h1{font-family:" << family(l.fontHeading, false) << ";font-size:" << sz(l.sizeTitle) << ";font-weight:600;margin:0 0 4px;line-height:1.25}\n"
      << "h2{font-family:" << family(l.fontHeading, false) << ";font-size:" << sz(l.sizeHeading) << ";font-weight:600;margin:0 0 8px;color:var(--text)}\n"
      << ".blk{margin:0 0 22px;break-inside:avoid}\n"
      << ".row{display:flex;gap:24px;align-items:flex-start}.row>.blk{flex:1 1 0;min-width:0}\n"
      << ".sub,.muted,.hint{color:var(--muted)}\n"
      << ".small{font-size:" << sz(l.sizeSmall) << "}\n"
      << ".pill{display:inline-block;color:#fff;border-radius:999px;padding:2px 12px;font-size:" << sz(l.sizeSmall) << ";font-weight:600}\n"
      << ".result{border:1px solid var(--line);border-radius:10px;padding:12px 16px;display:flex;align-items:center;gap:16px;flex-wrap:wrap}\n"
      << ".big{font-family:" << family(l.fontHeading, false) << ";font-size:" << sz(l.sizeTitle) << ";font-weight:600}\n"
      << "ul{margin:0;padding-left:0;list-style:none}li{padding:6px 0;border-bottom:1px solid var(--line)}\n"
      << ".tc,.mono{font-family:" << family(l.fontMono, true) << ";font-size:" << sz(l.sizeSmall + 0.5) << "}.tc{color:var(--muted);margin-right:10px}\n"
      << ".comment{white-space:pre-wrap;border-left:3px solid var(--accent);padding:4px 0 4px 14px}\n"
      << "table{border-collapse:collapse;width:100%}td,th{text-align:left;padding:6px 8px;border-bottom:1px solid var(--line);vertical-align:top}\n"
      << "th{font-size:" << sz(l.sizeSmall) << ";color:var(--muted);font-weight:600}td.n{text-align:right}td.mono{white-space:nowrap}\n"
      << ".header{display:flex;align-items:center;gap:16px;padding-bottom:12px;border-bottom:2px solid var(--accent)}\n"
      << ".header img{height:" << juce::String(l.logoHeightMm, 1) << "mm;width:auto}\n"
      << ".header .text{color:var(--muted);font-size:" << sz(l.sizeSmall) << ";white-space:pre-wrap}\n"
      << ".footer{color:var(--muted);font-size:" << sz(l.sizeSmall) << ";border-top:1px solid var(--line);padding-top:8px;white-space:pre-wrap}\n"
      << ".grid{display:grid;grid-template-columns:auto 1fr;gap:2px 18px}\n"
      << "</style></head><body>\n";

    // the header and footer blocks come from the style; the rest from the content
    auto block = [&](const SheetBlock& b) -> juce::String {
        if (b.id == "header") {
            const juce::String logo = logoUrl(l.logoPath), text = fill(l.headerText, c);
            if (logo.isEmpty() && text.trim().isEmpty()) return {};
            juce::String img = logo.isNotEmpty() ? "<img src=\"" + logo + "\" alt=\"\">" : juce::String();
            juce::String tx = text.trim().isNotEmpty() ? "<div class=\"text\">" + esc(text) + "</div>" : juce::String();
            // logo left: logo, text; centre: logo over the text; right: text, logo
            if (l.logoAlign == 1) return "<div class=\"header\" style=\"flex-direction:column;align-items:center;text-align:center\">" + img + tx + "</div>";
            if (l.logoAlign == 2) return "<div class=\"header\" style=\"justify-content:space-between\">" + (tx.isNotEmpty() ? tx : "<div></div>") + img + "</div>";
            return "<div class=\"header\">" + img + tx + "</div>";
        }
        if (b.id == "footer") {
            const juce::String text = fill(l.footerText, c);
            return text.trim().isEmpty() ? juce::String() : "<div class=\"footer\">" + esc(text) + "</div>";
        }
        auto it = c.blocks.find(b.id);
        return it == c.blocks.end() ? juce::String() : it->second;
    };
    // consecutive half blocks share a row (two at a time)
    std::vector<std::pair<juce::String, bool>> parts;
    for (auto& b : l.blocks) {
        if (!b.on) continue;
        const juce::String x = block(b);
        if (x.trim().isNotEmpty()) parts.push_back({ x, b.half });
    }
    for (size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].second && i + 1 < parts.size() && parts[i + 1].second) {
            h << "<div class=\"row\"><div class=\"blk\">" << parts[i].first << "</div><div class=\"blk\">" << parts[i + 1].first << "</div></div>\n";
            ++i;
        } else if (parts[i].second) {
            h << "<div class=\"row\"><div class=\"blk\">" << parts[i].first << "</div><div class=\"blk\"></div></div>\n";
        } else {
            h << "<div class=\"blk\">" << parts[i].first << "</div>\n";
        }
    }
    h << "</body></html>\n";
    return h;
}

// ---- files ----

std::vector<std::pair<juce::String, juce::MemoryBlock>> sheetFileData(const juce::String& baseName, const juce::String& html, const SheetLayout& l) {
    std::vector<std::pair<juce::String, juce::MemoryBlock>> out;
    if (l.writePdf && pdfAvailable()) {
        juce::MemoryBlock pdf; juce::String err;
        if (htmlToPdf(html, l.paper, l.marginMm, pdf, err)) out.push_back({ baseName + ".pdf", std::move(pdf) });
    }
    // HTML as asked, and always when no PDF could be made (so the sheet is never missing)
    if (l.writeHtml || out.empty()) out.push_back({ baseName + ".html", juce::MemoryBlock(html.toRawUTF8(), html.getNumBytesAsUTF8()) });
    return out;
}

int writeSheetFiles(const juce::File& base, const juce::String& html, const SheetLayout& l, juce::String& error) {
    int n = 0;
    for (auto& [name, data] : sheetFileData(base.getFileNameWithoutExtension(), html, l)) {
        const juce::File f = base.getParentDirectory().getChildFile(name);
        if (f.replaceWithData(data.getData(), data.getSize())) ++n;
        else error = TF("Could not write {1}", f.getFileName());
    }
    return n;
}

} // namespace mark
