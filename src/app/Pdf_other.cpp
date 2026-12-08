// Not on the Mac: no PDF writer (MARK runs on the Mac; this is for the build check and the tests).
#include "Pdf.h"
#include "I18n.h"   // N(): translated where the error is shown

namespace mark {

bool pdfAvailable() { return false; }

bool htmlToPdf(const juce::String&, int, double, juce::MemoryBlock&, juce::String& error) {
    error = N("PDF sheets need macOS: the HTML is written instead.");
    return false;
}

bool pdfToImages(const juce::MemoryBlock&, float, std::vector<juce::Image>& pages) {
    pages.clear();
    return false;
}

} // namespace mark
