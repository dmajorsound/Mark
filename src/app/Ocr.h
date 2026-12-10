#pragma once
// Text from a picture (a screenshot of the assignment in Moodle): the system's own text recognition
// (macOS: Vision, on this computer, German and English). Other systems: not available yet.
#include <juce_gui_basics/juce_gui_basics.h>

namespace mark::ocr {

bool available();
// the text of the image, line by line (top to bottom); false and `error` when nothing could be read
bool recognise(const juce::File& image, juce::String& text, juce::String& error);

} // namespace mark::ocr
