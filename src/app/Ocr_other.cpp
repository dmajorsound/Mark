#include "Ocr.h"
#include "Lang.h"

namespace mark::ocr {

bool available() { return false; }
bool recognise(const juce::File&, juce::String&, juce::String& error) {
    error = T("Reading text from a screenshot works on the Mac. Here: paste the text.");
    return false;
}

} // namespace mark::ocr
