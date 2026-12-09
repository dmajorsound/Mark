#pragma once
// Sheet layouts: how the feedback sheet (Teaching) and the QC report (Studio QC) look when MARK writes them.
// A layout is a list of blocks (on/off, order, width, own title / text / size / colours) plus a style (fonts,
// sizes, colours, logo, header and footer text, page). Layouts are saved as templates in <data folder>/sheet_layouts.json; one
// template per kind is the active one. The same HTML is written as .html and, on the Mac, printed to .pdf.
#include <juce_core/juce_core.h>
#include <map>
#include <string>
#include <vector>

namespace mark {

enum class SheetKind { Feedback, Report };

// how wide a block is; blocks that fit side by side share a row (e.g. 2/3 + 1/3, 1/2 + 1/2, 1/3 x 3)
enum class BlockWidth { Full = 0, TwoThirds = 1, Half = 2, Third = 3 };
double blockFraction(BlockWidth w);

struct SheetBlock {
    juce::String id;      // see sheetBlocks()
    bool on = true;
    BlockWidth width = BlockWidth::Full;
    // Bernd's own wording and look for this block; empty / 0 = the standard
    juce::String title;   // the heading (greeting: the "Hi {first}," line)
    juce::String text;    // a text under the heading; greeting and REAPER hint: replaces the standard text
    double fontSize = 0;  // pt
    juce::String colText, colFill;   // #rrggbb
};

struct SheetLayout {
    juce::String name = "Standard";   // i18n: no (a name; "Standard" is shown translated)
    SheetKind kind = SheetKind::Feedback;
    std::vector<SheetBlock> blocks;

    // fonts (any installed font; the PDF embeds it, an HTML file needs it on the reader's computer)
    juce::String fontHeading = "Mulish", fontBody = "Mulish", fontMono = "Red Hat Mono";   // i18n: no (a name; "Standard" is shown translated)
    double sizeTitle = 14.0, sizeHeading = 12.0, sizeBody = 10.0, sizeSmall = 8.0;   // pt

    // colours (#rrggbb)
    juce::String colAccent = "#8cc8f2", colText = "#1e2124", colMuted = "#596067", colLine = "#e3e6e9", colBackground = "#ffffff";
    juce::String colPass = "#2f7a43", colWarn = "#b8741a", colFail = "#b3372e", colInfo = "#5c6670";

    // logo and the texts around the sheet. Placeholders: {course} {teacher} {date} {time} {file} {exercise}
    juce::String logoPath;                    // PNG / JPG / SVG; embedded into the sheet
    // Placeholders also: {first} (the student's first name)
    int logoAlign = 2;                        // 0 left, 1 centre, 2 right
    double logoHeightMm = 14.0;
    juce::String headerText, footerText = "{date}, {time} / Bernd Dormayer";   // i18n: no (Bernd's standard footer)

    // page and output
    int paper = 0;                            // 0 A4, 1 US Letter
    double marginMm = 18.0;
    bool writeHtml = true, writePdf = true;
};

// one block as offered in the editor
struct SheetBlockInfo { const char* id; const char* name; const char* hint; };
const std::vector<SheetBlockInfo>& sheetBlocks(SheetKind k);
SheetLayout defaultSheetLayout(SheetKind k);
// the standard heading and text of a block in the sheet's language ("" = none); the editor shows them grey
juce::String sheetDefaultTitle(SheetKind k, const juce::String& id, bool de);
juce::String sheetDefaultText(SheetKind k, const juce::String& id, bool de);
bool sheetTextReplacesBody(const juce::String& id);   // greeting, REAPER hint
juce::String sheetBlockName(SheetKind k, const juce::String& id);

juce::var sheetLayoutToVar(const SheetLayout& l);
SheetLayout sheetLayoutFromVar(const juce::var& v);

// all templates of both kinds and the active one per kind (<data folder>/sheet_layouts.json)
struct SheetTemplates {
    std::vector<SheetLayout> layouts;
    juce::String activeFeedback = "Standard", activeReport = "Standard";   // i18n: no (a name; "Standard" is shown translated)
    const SheetLayout& active(SheetKind k) const;
    SheetLayout* find(SheetKind k, const juce::String& name);
    juce::StringArray names(SheetKind k) const;
};
SheetTemplates loadSheetTemplates();
void saveSheetTemplates(const SheetTemplates& t);
// the active layout from disk (read each time a sheet is written, so a change in the settings counts at once)
SheetLayout activeSheetLayout(SheetKind k);

// the parts a sheet is made of: one HTML fragment per block id (empty: the block has nothing to show)
struct SheetContent {
    juce::String lang = "en";                 // <html lang>
    juce::String title;                       // <title>
    std::map<juce::String, juce::String> blocks;   // the generated part of each block (without its heading)
    std::map<juce::String, juce::String> values;   // for the placeholders: course, teacher, file, exercise
    bool appendix = true;                     // false: the blocks after "appendix" are left out (the preset says)
};
// the whole page: CSS from the style, the blocks in the layout's order
juce::String renderSheet(const SheetLayout& l, const SheetContent& c);
juce::String sheetStatusColour(const SheetLayout& l, int status);   // 0 pass, 1 warn, 2 fail, 3 info

// writes "<base>.html" and/or "<base>.pdf" as the layout says; returns the number of files written
int writeSheetFiles(const juce::File& base, const juce::String& html, const SheetLayout& l, juce::String& error);
// the same as data (for the Moodle zip): file name -> bytes
std::vector<std::pair<juce::String, juce::MemoryBlock>> sheetFileData(const juce::String& baseName, const juce::String& html, const SheetLayout& l);

} // namespace mark
