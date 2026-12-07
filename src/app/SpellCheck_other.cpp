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

juce::String tidy(const juce::String& text, int& fixes) {
    juce::String t = text;
    // two or more spaces -> one (not at line starts: indents stay)
    for (int i = t.indexOf("  "); i > 0; i = t.indexOf(i, "  "))
        if (t[i - 1] != '\n') { t = t.replaceSection(i, 1, {}); ++fixes; } else ++i;
    // no space before , . ! ? : ;
    for (const char* pm : { " ,", " .", " !", " ?", " :", " ;" })
        for (int i = t.indexOf(pm); i >= 0; i = t.indexOf(i, pm)) {
            // keep " ..." (an ellipsis after a space is wanted) and numbers like " .5"
            if (pm[1] == '.' && (t.substring(i + 1, i + 4) == "..." || juce::CharacterFunctions::isDigit(t[i + 2]))) { ++i; continue; }
            t = t.replaceSection(i, 1, {}); ++fixes;
        }
    // a capital letter at the start of the text and of every sentence (after . ! ? and a space or new line);
    // not after an abbreviation like "z.B." or "e.g." (a dot two characters before)
    bool start = true;
    for (int i = 0; i < t.length(); ++i) {
        const juce::juce_wchar c = t[i];
        if (juce::CharacterFunctions::isLetter(c)) {
            if (start) {
                const juce::juce_wchar up = juce::CharacterFunctions::toUpperCase(c);
                if (up != c) { t = t.replaceSection(i, 1, juce::String::charToString(up)); ++fixes; }
            }
            start = false;
        } else if (c == '.' || c == '!' || c == '?') {
            start = i + 1 < t.length() && juce::CharacterFunctions::isWhitespace(t[i + 1]) && !(c == '.' && i > 1 && t[i - 2] == '.');
        } else if (!juce::CharacterFunctions::isWhitespace(c) && c != '"' && c != '(' && c != '-') start = false;
    }
    return t;
}

juce::String autocorrect(const juce::String& text, const juce::String& lang, int& fixes) {
    fixes = 0;
    juce::String t = text;
    auto r = check(t, lang);
    for (int k = r.size(); --k >= 0;) {   // from the back, so the earlier ranges stay right
        const juce::String w = t.substring(r[k].getStart(), r[k].getEnd());
        const auto s = suggestions(w, lang);
        if (!s.isEmpty() && s[0] != w) { t = t.replaceSection(r[k].getStart(), r[k].getLength(), s[0]); ++fixes; }
    }
    return tidy(t, fixes);
}

} // namespace mark::spell
