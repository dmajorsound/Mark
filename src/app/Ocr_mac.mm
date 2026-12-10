// Text recognition with the system's Vision framework: on this computer, nothing leaves it.
#include "Ocr.h"
#include "Lang.h"
#include <algorithm>
#import <AppKit/AppKit.h>
#import <Vision/Vision.h>

namespace mark::ocr {

bool available() { return true; }

bool recognise(const juce::File& image, juce::String& text, juce::String& error) {
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath: [NSString stringWithUTF8String: image.getFullPathName().toRawUTF8()]];
        VNImageRequestHandler* handler = [[[VNImageRequestHandler alloc] initWithURL: url options: @{}] autorelease];
        VNRecognizeTextRequest* req = [[[VNRecognizeTextRequest alloc] init] autorelease];
        req.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
        req.usesLanguageCorrection = YES;
        req.recognitionLanguages = @[ @"de-DE", @"en-US" ];   // i18n: no
        NSError* err = nil;
        if (![handler performRequests: @[ req ] error: &err]) {
            error = T("The picture could not be read.");
            return false;
        }
        // one entry per line of text; Vision's boxes have their origin at the bottom left: sort top to bottom
        struct Line { double top, left; juce::String s; };
        std::vector<Line> lines;
        for (VNRecognizedTextObservation* o in req.results) {
            VNRecognizedText* best = [[o topCandidates: 1] firstObject];
            if (best == nil) continue;
            const CGRect b = o.boundingBox;
            lines.push_back({ 1.0 - (b.origin.y + b.size.height), b.origin.x, juce::String::fromUTF8([best.string UTF8String]) });
        }
        if (lines.empty()) { error = T("No text found in the picture."); return false; }
        std::stable_sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return std::abs(a.top - b.top) < 0.008 ? a.left < b.left : a.top < b.top; });
        juce::String out;
        double lastTop = -1.0;
        for (auto& l : lines) {
            // pieces on the same height are one line (a name on the left, its points on the right)
            if (lastTop >= 0 && std::abs(l.top - lastTop) < 0.008) out << " " << l.s;
            else { if (out.isNotEmpty()) out << "\n"; out << l.s; }
            lastTop = l.top;
        }
        text = out;
        return true;
    }
}

} // namespace mark::ocr
