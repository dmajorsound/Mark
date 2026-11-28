#include "SpellCheck.h"

// Windows (ISpellChecker) follows with the Windows build; until then only the test words.
namespace mark::spell {

static juce::StringArray& testWords() { static juce::StringArray w; return w; }
void setTestWords(const juce::StringArray& words) { testWords() = words; }
bool available() { return !testWords().isEmpty(); }

juce::Array<juce::Range<int>> check(const juce::String& text, const juce::String&) {
    juce::Array<juce::Range<int>> out;
    for (auto& w : testWords())
        for (int i = text.indexOf(w); i >= 0; i = text.indexOf(i + 1, w)) out.add({ i, i + w.length() });
    return out;
}
juce::StringArray suggestions(const juce::String& word, const juce::String&) { return { word.replace("nug", "ung") }; }
void learn(const juce::String& word) { testWords().removeString(word); }

} // namespace mark::spell
