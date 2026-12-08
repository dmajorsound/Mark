#pragma once
// The language of MARK: English in the code, German from a table (resources/i18n/de.txt, built into the app).
//   tr("Sample rate")             -> "Abtastrate" when German is on, else the text itself
//   trf("{1} bad frames", n)      -> "{1}" ... replaced in order, after the translation
// A text missing in the table stays English (tools/check_i18n.py lists every text that has no German yet).
#include <string>
#include <vector>

namespace mark {

enum class Lang { En, De };

void setLanguage(Lang l);
Lang language();
inline bool german() { return language() == Lang::De; }

// the table: lines  "English" = "Deutsch"   (# starts a comment; \" \n \\ inside the quotes)
// returns the number of entries read
int loadTranslations(const std::string& tableText);

const char* tr(const char* en);
// a text that is shown now, in the other language: German -> English uses the table backwards (for the
// labels already on screen when the language is switched). Unknown texts come back unchanged.
std::string retranslate(const std::string& shown, Lang to);
std::string tr(const std::string& en);
// marks a text for the table without translating it here (it is translated where it is shown)
constexpr const char* N(const char* en) { return en; }

// arguments for trf
inline std::string toArg(const std::string& s) { return s; }
inline std::string toArg(const char* s) { return s; }
inline std::string toArg(int v) { return std::to_string(v); }
inline std::string toArg(long v) { return std::to_string(v); }
inline std::string toArg(long long v) { return std::to_string(v); }
inline std::string toArg(size_t v) { return std::to_string(v); }

// {1} {2} ... in the translated text are replaced by the arguments
std::string trf(const char* en, const std::vector<std::string>& args);
template <class... A> std::string trf(const char* en, const A&... a) { return trf(en, std::vector<std::string> { toArg(a)... }); }

} // namespace mark
