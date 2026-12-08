#pragma once
// HTML -> PDF. On the Mac WebKit lays the sheet out and prints it to a PDF (paged, fonts embedded), the same
// engine Safari prints with. Elsewhere there is no PDF writer: htmlToPdf() says so and returns false.
#include <juce_graphics/juce_graphics.h>
#include <vector>

namespace mark {

bool pdfAvailable();
// paper: 0 A4, 1 US Letter. Runs on the message thread and waits until the PDF is written.
bool htmlToPdf(const juce::String& html, int paper, double marginMm, juce::MemoryBlock& out, juce::String& error);
// the pages of a PDF as pictures (the preview in the settings); false where there is no PDF renderer
bool pdfToImages(const juce::MemoryBlock& pdf, float pixelsPerPoint, std::vector<juce::Image>& pages);

} // namespace mark
