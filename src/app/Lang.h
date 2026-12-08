#pragma once
// The app's side of the language (src/core/I18n.h): T(text) gives the text in MARK's language,
// TF(text, n) fills in {1} {2} ... after the translation. Hints (the status line under the
// mouse) stay English in the components and are translated when they are shown.
#include "I18n.h"
#include <juce_core/juce_core.h>

namespace juce { class Component; }

namespace mark {

inline juce::String T(const char* en) { return juce::String::fromUTF8(tr(en)); }
inline juce::String T(const juce::String& en) { return juce::String::fromUTF8(tr(en.toStdString()).c_str()); }

inline std::string langArg(const juce::String& s) { return s.toStdString(); }
inline std::string langArg(const std::string& s) { return s; }
inline std::string langArg(const char* s) { return s; }
inline std::string langArg(int v) { return std::to_string(v); }
inline std::string langArg(long long v) { return std::to_string(v); }
inline std::string langArg(size_t v) { return std::to_string(v); }
inline std::string langArg(double v) { return juce::String(v).toStdString(); }
template <class... A> juce::String TF(const char* en, const A&... a) {
    return juce::String::fromUTF8(trf(en, std::vector<std::string> { langArg(a)... }).c_str());
}

// the German table, built into the app (resources/i18n/de.txt); call once at the start
void loadLanguageTable();
// the table and the language from MARK's settings: before the first window is built
void initLanguageFromSettings();
// after a switch: the texts already on screen (buttons, labels, combo boxes, window titles) change language
void retranslateAllWindows(Lang to);
void retranslateTree(juce::Component& c, Lang to);   // one component and everything in it

} // namespace mark
