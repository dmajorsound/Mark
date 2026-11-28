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

void learn(const juce::String& word) {
    @autoreleasepool { [[NSSpellChecker sharedSpellChecker] learnWord: ns(word)]; }
}

} // namespace mark::spell
