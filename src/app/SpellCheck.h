#pragma once
// Spell check for Bernd's feedback texts: the system's own checker (macOS: the same spelling and grammar as in Mail
// and Pages, with the user dictionary; Windows: a later build). Offline, German and English.
#include <juce_gui_basics/juce_gui_basics.h>

namespace mark::spell {

bool available();
// misspelled ranges (character indices); lang "de" or "en"
juce::Array<juce::Range<int>> check(const juce::String& text, const juce::String& lang);
juce::StringArray suggestions(const juce::String& word, const juce::String& lang);
void learn(const juce::String& word);
// (tests: words that count as misspelled where the system has no checker)
void setTestWords(const juce::StringArray& words);

} // namespace mark::spell
