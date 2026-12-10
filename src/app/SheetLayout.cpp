#include "SheetLayout.h"
#include "Lang.h"
#include "Theme.h"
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
        { "top3",     N("The most important"), N("Up to three points, each with why and how to fix it in REAPER") },
        { "tips",     N("Tips"),              N("Your own markers") },
        { "criteria", N("Criteria"),          N("Points per criterion, as bars") },
        { "appendix", N("Appendix (page 2)"), N("A new page for all measurements; the preset can leave it out") },
        { "fix",      N("To fix"),            N("Fails and fault markers") },
        { "listen",   N("Timecodes to check"), N("Warnings, note markers and hints to listen to") },
        { "fine",     N("Positive file parameters"), N("What passed") },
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

double blockFraction(BlockWidth w) {
    switch (w) { case BlockWidth::TwoThirds: return 2.0 / 3.0; case BlockWidth::Half: return 0.5; case BlockWidth::Third: return 1.0 / 3.0; case BlockWidth::Full: break; }
    return 1.0;
}

SheetLayout defaultSheetLayout(SheetKind k) {
    SheetLayout l;
    l.kind = k;
    for (auto& b : sheetBlocks(k)) { SheetBlock x; x.id = b.id; l.blocks.push_back(x); }
    if (k == SheetKind::Feedback) {
        l.headerText = "Quality Control (QC) and Feedback Report";   // i18n: no (same in German and English)
    } else {
        for (auto& b : l.blocks) if (b.id == "header" || b.id == "notes") b.on = false;
    }
    return l;
}

// the sheet's own words (the sheet is in the app's language: German or English)
juce::String sheetDefaultTitle(SheetKind k, const juce::String& id, bool de) {
    if (k == SheetKind::Feedback) {
        if (id == "greeting") return de ? "Hallo {first}," : "Hi {first},";
        if (id == "comment") return de ? "Kommentar" : "Comment";
        if (id == "fix") return de ? "Korrigieren" : "To fix";
        if (id == "listen") return de ? "Timecode-Positionen (prüfen)"_u : juce::String("Timecode positions to check");
        if (id == "tips") return de ? "Tipps" : "Tips";
        if (id == "fine") return de ? "Erfüllte Dateiparameter"_u : juce::String("Positive file parameters");
        if (id == "criteria") return de ? "Kriterien" : "Criteria";
        if (id == "top3") return de ? "Das Wichtigste" : "What matters most";
        if (id == "appendix") return de ? "Anhang: alle Messwerte" : "Appendix: all measurements";
        return {};
    }
    if (id == "title") return "{file}";
    if (id == "summary") return de ? "Zusammenfassung" : "Summary";
    if (id == "findings") return de ? "Befunde" : "Findings";
    if (id == "markers") return de ? "Marker" : "Markers";
    if (id == "notes") return de ? "Anmerkungen" : "Notes";
    return {};
}
juce::String sheetDefaultText(SheetKind k, const juce::String& id, bool de) {
    if (k != SheetKind::Feedback) return {};
    if (id == "greeting") return de ? "hier ist das Feedback zu deiner Abgabe {file}." : "here is the feedback on your submission {file}.";
    if (id == "reaper") return de ? "Marker in REAPER: Neues Projekt anlegen, deine Abgabe importieren, dann im Region/Marker Manager (View) auf Import gehen und {csv} wählen (liegt im selben Ordner)."_u
                                  : juce::String("Markers in REAPER: create a new project, import your submission, then open the Region/Marker Manager (View), click Import and pick {csv} (in the same folder).");
    return {};
}
bool sheetTextReplacesBody(const juce::String& id) { return id == "greeting" || id == "reaper"; }

// ---- JSON ----

juce::var sheetLayoutToVar(const SheetLayout& l) {
    auto* o = new juce::DynamicObject();
    o->setProperty("name", l.name);
    o->setProperty("kind", l.kind == SheetKind::Feedback ? "feedback" : "report");
    juce::Array<juce::var> bl;
    for (auto& b : l.blocks) {
        auto* x = new juce::DynamicObject();
        x->setProperty("id", b.id); x->setProperty("on", b.on); x->setProperty("width", (int)b.width);
        if (b.title.isNotEmpty()) x->setProperty("title", b.title);
        if (b.text.isNotEmpty()) x->setProperty("text", b.text);
        if (b.fontSize > 0) x->setProperty("fontSize", b.fontSize);
        if (b.colText.isNotEmpty()) x->setProperty("colText", b.colText);
        if (b.colFill.isNotEmpty()) x->setProperty("colFill", b.colFill);
        bl.add(juce::var(x));
    }
    o->setProperty("blocks", bl);
    o->setProperty("fontHeading", l.fontHeading); o->setProperty("fontBody", l.fontBody); o->setProperty("fontMono", l.fontMono);
    o->setProperty("sizeTitle", l.sizeTitle); o->setProperty("sizeHeading", l.sizeHeading); o->setProperty("sizeBody", l.sizeBody); o->setProperty("sizeSmall", l.sizeSmall);
    o->setProperty("colAccent", l.colAccent); o->setProperty("colText", l.colText); o->setProperty("colMuted", l.colMuted);
    o->setProperty("colLine", l.colLine); o->setProperty("colRule", l.colRule); o->setProperty("colBackground", l.colBackground);
    o->setProperty("colPass", l.colPass); o->setProperty("colWarn", l.colWarn); o->setProperty("colFail", l.colFail); o->setProperty("colInfo", l.colInfo);
    o->setProperty("logoPath", l.logoPath); o->setProperty("logoAlign", l.logoAlign); o->setProperty("logoHeightMm", l.logoHeightMm);
    o->setProperty("headerText", l.headerText); o->setProperty("footerText", l.footerText); o->setProperty("fileName", l.fileName);
    o->setProperty("statusStyle", l.statusStyle); o->setProperty("iconStyle", l.iconStyle); o->setProperty("cornerPx", l.cornerPx); o->setProperty("statusPos", l.statusPos);
    o->setProperty("paper", l.paper); o->setProperty("marginMm", l.marginMm);
    o->setProperty("writeHtml", l.writeHtml); o->setProperty("writePdf", l.writePdf);
    o->setProperty("sizesV2", true);   // the sizes are 0.5.2's (no migration)
    o->setProperty("hdr056", true); o->setProperty("pkg056", true); o->setProperty("look056", true);   // the status colours and the logo size are 0.5.6's (no migration)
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
            if (!known) continue;
            SheetBlock sb;
            sb.id = id; sb.on = (bool)x["on"];
            // 0.5.1 had "half" (on / off)
            sb.width = x.hasProperty("width") ? (BlockWidth)juce::jlimit(0, 3, (int)x["width"]) : ((bool)x["half"] ? BlockWidth::Half : BlockWidth::Full);
            sb.title = x["title"].toString(); sb.text = x["text"].toString();
            sb.fontSize = x.hasProperty("fontSize") ? juce::jlimit(0.0, 48.0, (double)x["fontSize"]) : 0.0;
            sb.colText = x["colText"].toString(); sb.colFill = x["colFill"].toString();
            bl.push_back(sb);
        }
        for (auto& b : sheetBlocks(k)) {
            bool there = false;
            for (auto& x : bl) if (x.id == b.id) there = true;
            if (there) continue;
            SheetBlock sb; sb.id = b.id; sb.on = false;
            // 0.5.4: "The most important" (on, after the comment) and the appendix page (on, before "To fix")
            auto at = [&](const char* id, bool after) {
                for (size_t i = 0; i < bl.size(); ++i) if (bl[i].id == id) return bl.begin() + (long)i + (after ? 1 : 0);
                return bl.end();
            };
            if (b.id == "top3") { sb.on = true; bl.insert(at("comment", true), sb); continue; }
            if (b.id == "appendix") { sb.on = true; bl.insert(at("fix", false), sb); continue; }
            bl.push_back(sb);
        }
        l.blocks = bl;
    }
    str("fontHeading", l.fontHeading); str("fontBody", l.fontBody); str("fontMono", l.fontMono);
    dbl("sizeTitle", l.sizeTitle, 8, 48); dbl("sizeHeading", l.sizeHeading, 6, 36); dbl("sizeBody", l.sizeBody, 6, 24); dbl("sizeSmall", l.sizeSmall, 5, 20);
    str("colAccent", l.colAccent); str("colText", l.colText); str("colMuted", l.colMuted); str("colLine", l.colLine); str("colRule", l.colRule); str("colBackground", l.colBackground);
    str("colPass", l.colPass); str("colWarn", l.colWarn); str("colFail", l.colFail); str("colInfo", l.colInfo);
    str("logoPath", l.logoPath);
    if (v.hasProperty("logoAlign")) l.logoAlign = juce::jlimit(0, 2, (int)v["logoAlign"]);
    dbl("logoHeightMm", l.logoHeightMm, 4, 60);
    str("headerText", l.headerText); str("footerText", l.footerText); str("fileName", l.fileName);
    if (l.fileName.trim().isEmpty()) l.fileName = SheetLayout().fileName;
    if (v.hasProperty("statusPos")) l.statusPos = juce::jlimit(0, 4, (int)v["statusPos"]);
    if (v.hasProperty("statusStyle")) l.statusStyle = juce::jlimit(0, 2, (int)v["statusStyle"]);
    if (v.hasProperty("iconStyle")) l.iconStyle = juce::jlimit(0, 5, (int)v["iconStyle"]);
    dbl("cornerPx", l.cornerPx, 0, 16);
    if (v.hasProperty("paper")) l.paper = juce::jlimit(0, 1, (int)v["paper"]);
    dbl("marginMm", l.marginMm, 5, 40);
    bol("writeHtml", l.writeHtml); bol("writePdf", l.writePdf);
    if (!l.writeHtml && !l.writePdf) l.writeHtml = true;
    // 0.5.2: smaller standard sizes (14 / 12 / 10 / 8) and the standard footer with Bernd's name. Layouts still at the
    // old standard values take the new ones; values Bernd set himself stay
    const bool oldSizes = (l.sizeTitle == 22.0 || l.sizeTitle == 20.0) && l.sizeHeading == 15.0 && (l.sizeBody == 14.0 || l.sizeBody == 13.0) && l.sizeSmall == 12.0;
    if (oldSizes && !v.hasProperty("sizesV2")) { l.sizeTitle = 14.0; l.sizeHeading = 12.0; l.sizeBody = 10.0; l.sizeSmall = 8.0; }
    if (l.footerText == "{date}, {time}" || l.footerText == "{date} {time}" || l.footerText == "{date}, {time} / Bernd Dormayer" || l.footerText == "Feedback \"{exercise}\" | {teacher} | {date}") l.footerText = SheetLayout().footerText;
    // 0.5.6: framed verdict with the package icon (the traffic-light bar of the first drafts is replaced)
    if (!v.hasProperty("pkg056") && k == SheetKind::Feedback) { l.statusStyle = 1; l.iconStyle = 5; }
    // 0.5.6: the verdict sits in the points row, the header carries the title; greeting and verdict are no longer side by side
    if (!v.hasProperty("hdr056") && k == SheetKind::Feedback) {
        if (l.logoAlign == 0) l.logoAlign = 2;   // the logo (red star) sits at the right, the title at the left
        if (l.headerText.isEmpty()) { l.headerText = defaultSheetLayout(k).headerText; for (auto& b : l.blocks) if (b.id == "header") b.on = true; }
        SheetBlock *g = nullptr, *st = nullptr;
        for (auto& b : l.blocks) { if (b.id == "greeting") g = &b; if (b.id == "status") st = &b; }
        if (g && st && g->width == BlockWidth::Half && st->width == BlockWidth::Half) { g->width = BlockWidth::Full; st->width = BlockWidth::Full; }
    }
    // 0.5.5: the plainer sheet - the old pastel blue accent and line colour of the standard become the new ones
    if (l.colAccent.equalsIgnoreCase("#8cc8f2")) l.colAccent = SheetLayout().colAccent;
    if (l.colLine.equalsIgnoreCase("#e3e6e9")) l.colLine = SheetLayout().colLine;
    // 0.5.6: brighter status colours and a smaller logo; only the old standard values change, own choices stay
    if (!v.hasProperty("look056")) {
        const SheetLayout d;
        if (l.colPass.equalsIgnoreCase("#2f7a43")) l.colPass = d.colPass;
        if (l.colWarn.equalsIgnoreCase("#b8741a")) l.colWarn = d.colWarn;
        if (l.colFail.equalsIgnoreCase("#b3372e")) l.colFail = d.colFail;
        if (l.colWarn.equalsIgnoreCase("#ff9500")) l.colWarn = d.colWarn;
        if (l.fontHeading == "Mulish") l.fontHeading = d.fontHeading;   // the new standard fonts (only the old standard changes)
        if (l.fontBody == "Mulish") l.fontBody = d.fontBody;
        if (l.logoHeightMm == 14.0) l.logoHeightMm = d.logoHeightMm;
    }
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
        case 0: return colour(l.colPass, "#12b04a");
        case 1: return colour(l.colWarn, "#ffb020");
        case 2: return colour(l.colFail, "#f0372c");
        default: return colour(l.colInfo, "#5c6670");
    }
}

// light colours (orange, yellow) get dark text, the others white: the words must be readable on the bar
static bool isLightColour(const juce::String& hex) {
    const auto c = juce::Colour::fromString("ff" + hex.substring(1));
    return 0.299f * c.getFloatRed() + 0.587f * c.getFloatGreen() + 0.114f * c.getFloatBlue() > 0.62f;
}

juce::String sheetStatusBanner(const SheetLayout& l, int status, const juce::String& text) {
    const juce::String c = sheetStatusColour(l, status);
    // small chip: a colour square and the word (the layout's choice)
    if (l.statusStyle == 2) return "<div class=\"stw\"><span class=\"pill\" style=\"--c:" + c + "\">" + esc(text) + "</span></div>";
    const bool outline = l.statusStyle == 1;
    const juce::String ink = isLightColour(c) ? "#000000" : "#ffffff";
    // the symbol, drawn as SVG so it looks the same in the PDF and on every computer
    const char* glyph = status == 0 ? "<polyline points=\"6 12.5 10.5 17 18 7.5\"/>"                                                              // check
                      : status == 1 ? "<line x1=\"12\" y1=\"6\" x2=\"12\" y2=\"13.5\"/><line x1=\"12\" y1=\"17.5\" x2=\"12\" y2=\"17.6\"/>"   // exclamation mark
                      : "<line x1=\"7\" y1=\"7\" x2=\"17\" y2=\"17\"/><line x1=\"17\" y1=\"7\" x2=\"7\" y2=\"17\"/>";                           // cross
    juce::String svg;
    if (l.iconStyle == 1) svg = juce::String("<svg viewBox=\"0 0 24 24\" class=\"ic\" aria-hidden=\"true\">") + glyph + "</svg>";
    else if (l.iconStyle == 5) {   // a parcel with a mark: accepted (check), marked (exclamation mark), rejected (cross)
        const char* mk = status == 0 ? "<polyline points=\"16.4 19 18.4 21 21.8 17\"/>"
                       : status == 1 ? "<line x1=\"19\" y1=\"15.8\" x2=\"19\" y2=\"19.6\"/><line x1=\"19\" y1=\"21.6\" x2=\"19\" y2=\"21.7\"/>"
                       : "<line x1=\"16.8\" y1=\"16.8\" x2=\"21.2\" y2=\"21.2\"/><line x1=\"21.2\" y1=\"16.8\" x2=\"16.8\" y2=\"21.2\"/>";
        svg = juce::String("<svg viewBox=\"0 0 26 26\" class=\"pkg\" aria-hidden=\"true\"><polygon points=\"11 2 19.5 6.5 19.5 16 11 20.5 2.5 16 2.5 6.5\"/><polyline points=\"2.5 6.5 11 11 19.5 6.5\"/><line x1=\"11\" y1=\"11\" x2=\"11\" y2=\"20.5\"/>"
                            "<circle cx=\"19\" cy=\"19\" r=\"6\" class=\"dot\"/><g class=\"mk\">") + mk + "</g></svg>";
    } else if (l.iconStyle == 4) {   // a small traffic light: the lit lamp in the status colour (fail left, warn middle, pass right), the others dark
        // upright: red on top, then orange, green at the bottom
        // flat and quiet: no housing; the lit lamp in the bar's ink, the other two faint
        auto lamp = [&](int i, const char* y) { return juce::String("<circle cx=\"6\" cy=\"") + y + "\" r=\"3.4\" fill=\"currentColor\" opacity=\"" + (i == (status == 2 ? 0 : status == 1 ? 1 : 2) ? "1" : ".2") + "\"/>"; };
        svg = juce::String("<svg viewBox=\"0 0 12 28\" class=\"lamp\" aria-hidden=\"true\">") + lamp(0, "5") + lamp(1, "14") + lamp(2, "23") + "</svg>";
    } else if (l.iconStyle >= 2)   // a badge: filled circle or square with the symbol cut out in the bar's colour
        svg = juce::String("<svg viewBox=\"0 0 24 24\" class=\"ic badge\" aria-hidden=\"true\">") + (l.iconStyle == 2 ? "<circle cx=\"12\" cy=\"12\" r=\"12\" class=\"bg\"/>" : "<rect x=\"0\" y=\"0\" width=\"24\" height=\"24\" class=\"bg\"/>")
            + "<g class=\"gl\">" + glyph + "</g></svg>";
    // solid: bar in the status colour; outlined: white with a coloured frame and coloured words
    const juce::String vars = outline ? "--c:" + c + ";--fg:var(--text);--bf:" + c + ";--bs:#ffffff" : "--c:" + c + ";--fg:" + ink + ";--bf:" + ink + ";--bs:" + c;
    return "<div class=\"stw\"><div class=\"status" + juce::String(outline ? " outline" : "") + "\" style=\"" + vars + "\">" + svg + "<span>" + esc(text) + "</span></div></div>";
}

static juce::String fill(const juce::String& text, const SheetContent& c) {
    juce::String t = text;
    const auto now = juce::Time::getCurrentTime();
    t = t.replace("{date}", now.formatted("%d.%m.%Y")).replace("{time}", now.formatted("%H:%M"));
    for (auto& [k, v] : c.values) t = t.replace("{" + k + "}", v);
    return t;
}

// the page footer for engines that know @page margin boxes (Chrome): the text left, "page / pages" right
static juce::String footerBox(const SheetLayout& l, const SheetContent& c) {
    const juce::String text = fill(l.footerText, c).trim();
    if (text.isEmpty()) return {};
    const juce::String q = text.replace("\\", "\\\\").replace("\"", "\\\"").replace("\n", " ");
    const juce::String st = "font-size:" + juce::String(l.sizeSmall, 1) + "pt;font-family:" + family(l.fontBody, false) + ";color:#596067;";
    return "@bottom-left{content:\"" + q + "\";" + st + "}@bottom-right{content:counter(page) \" / \" counter(pages);" + st + "}";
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

// MARK's own fonts (Mulish, Red Hat Mono, Titillium Web, Ubuntu) travel inside the sheet when the layout uses them, so the HTML and the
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
    if (uses("Titillium Web")) css << face("Titillium Web", 400, MarkData::TitilliumWebRegular_ttf, MarkData::TitilliumWebRegular_ttfSize)
                                   << face("Titillium Web", 600, MarkData::TitilliumWebSemiBold_ttf, MarkData::TitilliumWebSemiBold_ttfSize)
                                   << face("Titillium Web", 700, MarkData::TitilliumWebBold_ttf, MarkData::TitilliumWebBold_ttfSize);
    if (uses("Ubuntu")) css << face("Ubuntu", 400, MarkData::UbuntuRegular_ttf, MarkData::UbuntuRegular_ttfSize)
                            << face("Ubuntu", 600, MarkData::UbuntuMedium_ttf, MarkData::UbuntuMedium_ttfSize)
                            << face("Ubuntu", 700, MarkData::UbuntuBold_ttf, MarkData::UbuntuBold_ttfSize);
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
      << "@page{size:" << paper << ";margin:" << m << ";" << footerBox(l, c) << "}\n"
      << "@media print{.footer{display:none}}\n"
      << ":root{--accent:" << colour(l.colAccent, "#2b3440") << ";--text:" << colour(l.colText, "#1e2124") << ";--muted:" << colour(l.colMuted, "#596067")
      << ";--rule:" << colour(l.colRule, "#e2003c") << ";--line:" << colour(l.colLine, "#e3e6e9") << ";--bg:" << colour(l.colBackground, "#ffffff") << "}\n"
      << "html{background:var(--bg)}\n"
      << "body{font-family:" << family(l.fontBody, false) << ";font-size:" << sz(l.sizeBody) << ";line-height:1.5;color:var(--text);background:var(--bg);margin:0 auto;padding:" << m
      << ";max-width:" << (l.paper == 1 ? "216mm" : "210mm") << ";box-sizing:border-box;-webkit-print-color-adjust:exact;print-color-adjust:exact}\n"
      << "@media print{body{padding:0;max-width:none}}\n"
      << "h1{font-family:" << family(l.fontHeading, false) << ";font-size:" << sz(l.sizeTitle) << ";font-weight:700;margin:0 0 4px;line-height:1.25}\n"
      << "h2{font-family:" << family(l.fontHeading, false) << ";font-size:" << sz(l.sizeHeading) << ";font-weight:700;margin:0 0 8px;color:var(--text);border-top:1.5px solid var(--rule);padding-top:6px}\n"
      << ".blk{margin:0 0 22px;break-inside:avoid}\n"
      << ".row{display:flex;gap:24px;align-items:flex-start;margin:0 0 22px}.row>.blk{min-width:0;margin:0}\n"
      << ".own{white-space:pre-wrap;margin:0 0 8px}\n"
      << ".sub,.muted,.hint{color:var(--muted)}\n"
      << ".small{font-size:" << sz(l.sizeSmall) << "}\n"
      << ".pill{display:inline-flex;align-items:center;gap:7px;font-weight:600;white-space:nowrap}.pill::before{content:'';width:0.775em;height:0.775em;background:var(--c,var(--text));flex:none}\n"
      // the status bar: a solid field, large, so the verdict is seen before anything is read
      << ".stw{text-align:right}\n"
      << ".status{display:inline-flex;align-items:center;gap:6px;max-width:100%;text-align:left;background:var(--c);color:var(--fg);padding:3px 9px 3px 6px;font-family:" << family(l.fontHeading, false)
      << ";font-size:" << sz(l.sizeBody * 1.05) << ";font-weight:700;line-height:1.2}\n"
      << ".status svg.lamp{width:.9em;height:2.1em;fill:none;stroke:none}\n"
      << ".status.outline{background:transparent;border:2px solid var(--c);padding:3px 11px 3px 8px;gap:8px}.status.outline svg{color:var(--c)}\n"
      << ".status svg.pkg{width:1.9em;height:1.9em;stroke-width:1.7;stroke-linejoin:round;stroke-linecap:round}.status svg.pkg .dot{fill:var(--c);stroke:var(--bs);stroke-width:1.6}.status svg.pkg .mk{stroke:var(--bs);stroke-width:1.7}\n"
      << ".status svg{width:1.15em;height:1.15em;flex:none;fill:none;stroke:currentColor;stroke-width:3.2;stroke-linecap:square;stroke-linejoin:miter}\n"
      << ".status svg.badge{width:1.3em;height:1.3em}.status svg.badge .bg{fill:var(--bf);stroke:none}.status svg.badge .gl{stroke:var(--bs);stroke-width:3.4}\n"
      << ".status,.bar,.bar>span,.crit .bar{border-radius:" << juce::String(l.cornerPx, 1) << "px}.status svg.badge rect.bg{rx:" << juce::String(l.cornerPx / 2.0, 1) << "px}\n"
      << ".pill::before{border-radius:min(" << juce::String(l.cornerPx, 1) << "px,50%)}\n"
      << ".result{border-top:1.5px solid var(--rule);padding:10px 0 0;display:grid;grid-template-columns:1fr auto 1fr;column-gap:28px;align-items:center}\n"
      << ".result .rl{grid-column:1;grid-row:1;text-align:left}.result .stw{grid-column:2;grid-row:1;text-align:center}.result>.pill{grid-column:3;grid-row:1;justify-self:end}.result .only{grid-column:1/-1;grid-row:2;text-align:center;margin-top:6px}\n"
      << ".result.vr .stw{grid-column:3;justify-self:end}.result.vr>.pill{grid-column:2;justify-self:center}.stblock .stw{text-align:inherit}\n"
      << ".big{font-family:" << family(l.fontHeading, false) << ";font-size:" << sz(l.sizeTitle) << ";font-weight:700}\n"
      << "ul{margin:0;padding-left:0;list-style:none}li{padding:6px 0;border-bottom:1px solid var(--line)}li:last-child{border-bottom:none}\n"
      << ".tc,.mono{font-family:" << family(l.fontMono, true) << ";font-size:" << sz(l.sizeSmall + 0.5) << "}.tc{color:var(--muted);margin-right:10px}\n"
      << ".comment{white-space:pre-wrap}\n"
      << "table{border-collapse:collapse;width:100%}td,th{text-align:left;padding:6px 8px;border-bottom:1px solid var(--line);vertical-align:top}\n"
      << "th{font-size:" << sz(l.sizeSmall) << ";color:var(--muted);font-weight:600}td.n{text-align:right}td.mono{white-space:nowrap}\n"
      << ".header{display:flex;align-items:center;gap:16px;padding-bottom:10px;border-bottom:1.5px solid var(--rule)}\n"
      << ".header img{height:" << juce::String(l.logoHeightMm, 1) << "mm;width:auto}\n"
      << ".header .text{font-family:" << family(l.fontHeading, false) << ";font-weight:700;color:var(--text);font-size:" << sz(l.sizeBody) << ";white-space:nowrap}\n"
      << ".footer{color:var(--muted);font-size:" << sz(l.sizeSmall) << ";border-top:1px solid var(--line);padding-top:8px;white-space:pre-wrap}\n"
      << ".grid{display:grid;grid-template-columns:auto 1fr;gap:2px 18px}\n"
      // "The most important": numbered points, why and how under each
      << ".pt{display:grid;grid-template-columns:18px 1fr;gap:0 10px;padding:8px 0;border-bottom:1px solid var(--line);break-inside:avoid}.pt:last-child{border-bottom:none}\n"
      << ".pt .no{font-family:" << family(l.fontHeading, false) << ";font-weight:600;color:var(--muted)}\n"
      << ".pt .what{font-weight:600}.pt .why,.pt .how{color:var(--muted);margin-top:2px}.pt .how b,.pt .why b{color:var(--text);font-weight:600}\n"
      // criteria as bars
      << ".crit{display:grid;grid-template-columns:minmax(120px,38%) 1fr auto;gap:6px 14px;align-items:center}\n"
      << ".bar{height:4px;background:var(--line)}.bar>span{display:block;height:100%;background:var(--accent)}\n"
      << ".crit .n{font-family:" << family(l.fontMono, true) << ";font-size:" << sz(l.sizeSmall + 0.5) << ";text-align:right;white-space:nowrap}\n"
      << ".crit .tot{font-weight:600;padding-top:4px}\n"
      << ".sep{color:var(--muted);font-size:" << sz(l.sizeSmall) << ";margin:10px 0 2px}\n"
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
            // on screen: a line at the end; in print: the page footer (@page box here, stamped on the Mac - see Pdf_mac.mm)
            return text.trim().isEmpty() ? juce::String() : "<meta name=\"mark-footer\" content=\"" + esc(text) + "\"><div class=\"footer\">" + esc(text) + "</div>";
        }
        // heading (own or standard), own text, then what MARK generated
        const bool de = c.lang == "de";
        auto it = c.blocks.find(b.id);
        const juce::String body = it == c.blocks.end() ? juce::String() : it->second;
        if (body.trim().isEmpty() && !sheetTextReplacesBody(b.id)) return {};   // nothing to show (e.g. no tips)
        const juce::String title = fill(b.title.isNotEmpty() ? b.title : sheetDefaultTitle(l.kind, b.id, de), c)
                                       .replace(" ,", ",").trim();   // "Hallo ," without a first name: "Hallo,"
        const bool h1 = b.id == "greeting" || b.id == "title";
        juce::String out;
        if (title.isNotEmpty()) out << (h1 ? "<h1>" : "<h2>") << esc(title) << (h1 ? "</h1>\n" : "</h2>\n");
        const juce::String own = fill(b.text, c).trim();
        if (sheetTextReplacesBody(b.id)) {
            if (own.isNotEmpty()) out << "<div class=\"" << (b.id == "reaper" ? "small muted" : "sub") << " own\">" << esc(own) << "</div>";
            else out << body;
        } else {
            if (own.isNotEmpty()) out << "<div class=\"own\">" << esc(own) << "</div>\n";
            out << body;
        }
        return out;
    };
    // each block's own size and colours
    auto blockStyle = [&](const SheetBlock& b) {
        juce::String st;
        if (b.fontSize > 0) st << "font-size:" << sz(b.fontSize) << ";";
        if (const auto tc = colour(b.colText, ""); tc.isNotEmpty()) st << "--text:" << tc << ";--muted:" << tc << ";color:" << tc << ";";
        if (const auto fc = colour(b.colFill, ""); fc.isNotEmpty()) st << "background:" << fc << ";padding:10px 14px;border-radius:" << juce::String(l.cornerPx, 1) << "px;";
        return st.isEmpty() ? juce::String() : " style=\"" + st + "\"";
    };
    // blocks side by side while they fit in one row (2/3 + 1/3, 1/2 + 1/2, 1/3 x 3); a full-width block stands alone
    struct Part { juce::String html, style; double frac; };
    std::vector<Part> parts;
    bool inAppendix = false;
    size_t appendixAt = SIZE_MAX;
    for (auto& b : l.blocks) {
        if (!b.on) continue;
        if (b.id == "appendix") {
            inAppendix = true;
            if (!c.appendix) continue;
            // the heading on a new page (only kept when something follows, see below)
            const bool de = c.lang == "de";
            const juce::String title = fill(b.title.isNotEmpty() ? b.title : sheetDefaultTitle(l.kind, b.id, de), c).trim();
            const juce::String own = fill(b.text, c).trim();
            appendixAt = parts.size();
            parts.push_back({ "<h2>" + esc(title) + "</h2>" + (own.isNotEmpty() ? "<div class=\"own muted\">" + esc(own) + "</div>" : juce::String()),
                              " style=\"break-before:page;page-break-before:always;border-top:2px solid var(--rule);padding-top:10px\"", 1.0 });
            continue;
        }
        if (inAppendix && !c.appendix && b.id != "footer") continue;   // the preset leaves the appendix out
        const juce::String x = block(b);
        if (x.trim().isNotEmpty()) parts.push_back({ x, blockStyle(b), blockFraction(b.width) });
    }
    // an appendix heading with nothing after it (but the footer) goes
    if (appendixAt != SIZE_MAX) {
        bool content = false;
        for (size_t i = appendixAt + 1; i < parts.size(); ++i) if (!parts[i].html.contains("class=\"footer\"")) content = true;
        if (!content) parts.erase(parts.begin() + (long)appendixAt);
    }
    for (size_t i = 0; i < parts.size();) {
        if (parts[i].frac >= 0.999) { h << "<div class=\"blk\"" << parts[i].style << ">" << parts[i].html << "</div>\n"; ++i; continue; }
        double used = 0.0;
        h << "<div class=\"row\">";
        while (i < parts.size() && parts[i].frac < 0.999 && used + parts[i].frac <= 1.0001) {
            h << "<div class=\"blk\" style=\"flex:" << juce::String(parts[i].frac, 4) << " 1 0" << (parts[i].style.isNotEmpty() ? ";" + parts[i].style.fromFirstOccurrenceOf("style=\"", false, false).upToLastOccurrenceOf("\"", false, false) : juce::String())
              << "\">" << parts[i].html << "</div>";
            used += parts[i].frac; ++i;
        }
        if (used < 0.999) h << "<div style=\"flex:" << juce::String(1.0 - used, 4) << " 1 0\"></div>";   // the rest of the row stays empty
        h << "</div>\n";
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
