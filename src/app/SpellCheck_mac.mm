#include "SpellCheck.h"
#import <AppKit/AppKit.h>

namespace mark::spell {

static NSString* ns(const juce::String& s) { return [NSString stringWithUTF8String: s.toRawUTF8()]; }

bool available() { return true; }
void setTestWords(const juce::StringArray&) {}

juce::Array<juce::Range<int>> check(const juce::String& text, const juce::String& lang) {
    juce::Array<juce::Range<int>> out;
    @autoreleasepool {
        NSSpellChecker* sc = [NSSpellChecker sharedSpellChecker];
        NSString* s = ns(text);
        NSString* l = ns(lang);
        NSInteger pos = 0;
        while (pos < (NSInteger) s.length) {
            const NSRange r = [sc checkSpellingOfString: s startingAt: pos language: l wrap: NO inSpellDocumentWithTag: 0 wordCount: nullptr];
            if (r.location == NSNotFound || r.length == 0) break;
            // NSString counts UTF-16 units; convert to characters (umlauts are one unit, emoji two)
            const int start = juce::String::fromUTF8([[s substringToIndex: r.location] UTF8String]).length();
            const int len = juce::String::fromUTF8([[s substringWithRange: r] UTF8String]).length();
            out.add({ start, start + len });
            pos = (NSInteger) (r.location + r.length);
        }
    }
    return out;
}

juce::StringArray suggestions(const juce::String& word, const juce::String& lang) {
    juce::StringArray out;
    @autoreleasepool {
        NSString* w = ns(word);
        NSArray<NSString*>* g = [[NSSpellChecker sharedSpellChecker] guessesForWordRange: NSMakeRange(0, w.length) inString: w language: ns(lang) inSpellDocumentWithTag: 0];
        for (NSString* x in g) { out.add(juce::String::fromUTF8([x UTF8String])); if (out.size() >= 6) break; }
    }
    return out;
}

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
    juce::String out = text;
    @autoreleasepool {
        NSSpellChecker* sc = [NSSpellChecker sharedSpellChecker];
        NSMutableString* s = [NSMutableString stringWithString: ns(text)];
        NSString* l = ns(lang);
        NSInteger pos = 0;
        while (pos < (NSInteger) s.length) {
            const NSRange r = [sc checkSpellingOfString: s startingAt: pos language: l wrap: NO inSpellDocumentWithTag: 0 wordCount: nullptr];
            if (r.location == NSNotFound || r.length == 0) break;
            // the autocorrection macOS would make while typing; else the first suggestion
            NSString* fix = [sc correctionForWordRange: r inString: s language: l inSpellDocumentWithTag: 0];
            if (fix == nil) {
                NSArray<NSString*>* g = [sc guessesForWordRange: r inString: s language: l inSpellDocumentWithTag: 0];
                if (g.count > 0) fix = g[0];
            }
            if (fix != nil && ![fix isEqualToString: [s substringWithRange: r]]) {
                [s replaceCharactersInRange: r withString: fix];
                ++fixes;
                pos = (NSInteger) (r.location + fix.length);
            } else pos = (NSInteger) (r.location + r.length);
        }
        out = juce::String::fromUTF8([s UTF8String]);
    }
    return tidy(out, fixes);
}

void learn(const juce::String& word) {
    @autoreleasepool { [[NSSpellChecker sharedSpellChecker] learnWord: ns(word)]; }
}

} // namespace mark::spell
