// The Mac build's PDF self-test: a feedback sheet and a QC report go through WebKit into PDFs, which are drawn
// back into pictures. Fails when a PDF is missing, has no page or comes out blank (the classic WebKit print bug).
#include "../src/app/SheetEditor.h"
#include "../src/app/Feedback.h"
#include "../src/app/Export.h"
#include "../src/app/Pdf.h"
#include <cstdio>

using namespace mark;

// share of pixels that are not near-white
static double inked(const juce::Image& img) {
    int dark = 0, all = 0;
    for (int y = 0; y < img.getHeight(); y += 3)
        for (int x = 0; x < img.getWidth(); x += 3) {
            ++all;
            if (img.getPixelAt(x, y).getBrightness() < 0.85f) ++dark;
        }
    return all ? (double)dark / all : 0.0;
}

static bool one(const char* what, const juce::String& html, const SheetLayout& l, const juce::File& outDir) {
    juce::MemoryBlock pdf; juce::String err;
    if (!htmlToPdf(html, l.paper, l.marginMm, pdf, err)) { std::printf("FAIL %s: %s\n", what, err.toRawUTF8()); return false; }
    std::vector<juce::Image> pages;
    if (!pdfToImages(pdf, 1.0f, pages)) { std::printf("FAIL %s: the PDF cannot be read back\n", what); return false; }
    const double ink = inked(pages[0]);
    std::printf("%s: %d bytes, %d page(s), %.1f %% ink on page 1, %dx%d px\n", what, (int)pdf.getSize(), (int)pages.size(), ink * 100.0, pages[0].getWidth(), pages[0].getHeight());
    if (outDir != juce::File()) outDir.getChildFile(juce::String(what) + ".pdf").replaceWithData(pdf.getData(), pdf.getSize());
    if (ink < 0.005) { std::printf("FAIL %s: page 1 is blank\n", what); return false; }
    // A4 at 1 px per point: 595 x 842
    if (std::abs(pages[0].getWidth() - (l.paper == 1 ? 612 : 595)) > 2) { std::printf("FAIL %s: wrong paper width\n", what); return false; }
    return true;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outDir = argc > 1 ? juce::File(argv[1]) : juce::File();
    if (outDir != juce::File()) outDir.createDirectory();
    Preset p = Preset::builtIn().front();
    FeedbackInfo info; info.lang = "de"; info.teacher = "Teacher"; info.course = "Sound for Animation";
    bool ok = true;
    {
        SheetLayout l = defaultSheetLayout(SheetKind::Feedback);
        ok &= one("feedback_standard", feedbackHtml(sampleItemForSheets(false), p, info, &l), l, outDir);
        l.paper = 1; l.fontHeading = "Red Hat Mono"; l.colAccent = "#3d7fb8";
        for (auto& b : l.blocks) if (b.id == "status" || b.id == "result") b.width = BlockWidth::Half;
        ok &= one("feedback_letter_mono", feedbackHtml(sampleItemForSheets(false), p, info, &l), l, outDir);
    }
    {
        SheetLayout l = defaultSheetLayout(SheetKind::Report);
        // a long report: many markers, so it runs over more than one page
        Item it = sampleItemForSheets(true);
        for (int i = 0; i < 80; ++i) { Marker m; m.id = 100 + i; m.time = 20.0 * i; m.text = "Note " + std::to_string(i + 1); m.status = Status::Warn; it.markers.push_back(m); }
        juce::MemoryBlock pdf; juce::String err;
        ok &= one("report_long", reportHtml(it, p, 25.0, &l), l, outDir);
        if (htmlToPdf(reportHtml(it, p, 25.0, &l), l.paper, l.marginMm, pdf, err)) {
            std::vector<juce::Image> pages;
            pdfToImages(pdf, 0.5f, pages);
            if (pages.size() < 2) { std::printf("FAIL report_long: %d page(s), expected more than one\n", (int)pages.size()); ok = false; }
        }
    }
    std::printf(ok ? "all PDF tests passed\n" : "PDF tests FAILED\n");
    return ok ? 0 : 1;
}
