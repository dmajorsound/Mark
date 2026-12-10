#pragma once
// The feedback texts Bernd can edit (Settings > Texts), in German and English:
//  - phrases: ready sentences for the feedback comment, grouped (by criterion name, plus "General")
//  - help per check: why it matters and how to fix it in REAPER (on the feedback sheet under each point)
// The built-in defaults are below; Bernd's edits are kept in <data folder>/texts.json.
#include <juce_core/juce_core.h>
#include <vector>

namespace mark {

struct PhraseGroup {
    juce::String name;          // a criterion name as in the preset ("Sound design"), or "General"
    juce::StringArray lines;
};
struct CheckHelp { juce::String why, how; };

// the phrases in a language ("de" / "en")
const std::vector<PhraseGroup>& phrases(const juce::String& lang);
// why / how for a check id ("lufs", "tp" ...); empty when there is none
CheckHelp checkHelp(const juce::String& lang, const juce::String& checkId);

// the editable text form (Settings): "[Group]" lines, then one phrase per line; for help:
// "[id · name]" then "Why: ..." and "How: ..." (German: "Warum:" / "Wie:")
juce::String phrasesAsText(const juce::String& lang);
juce::String helpAsText(const juce::String& lang);
void setPhrasesFromText(const juce::String& lang, const juce::String& text);
void setHelpFromText(const juce::String& lang, const juce::String& text);
void resetTexts(const juce::String& lang, bool phrasesToo, bool helpToo);   // back to the built-in defaults
juce::File textsFile();
void reloadTexts();   // after texts.json was replaced (import of settings)
// a group name and a criterion name mean the same (case, and the built-in names in German and English)
bool sameGroup(const juce::String& a, const juce::String& b);

} // namespace mark
