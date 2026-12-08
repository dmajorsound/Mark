// HTML -> PDF on the Mac: an off-screen WebKit view loads the sheet, then AppKit prints it into a PDF file
// (paged at the paper size, fonts embedded). The same PDF, drawn into images, is the preview in the settings.
#include "Pdf.h"
#include "I18n.h"   // N(): translated where the error is shown
#include <cmath>
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

// waits for the page to load (WebKit tells its navigation delegate)
@interface MarkPdfLoad : NSObject <WKNavigationDelegate>
@property (nonatomic) BOOL done;
@property (nonatomic) BOOL failed;
@end
@implementation MarkPdfLoad
- (void)webView:(WKWebView*)w didFinishNavigation:(WKNavigation*)n { (void)w; (void)n; self.done = YES; }
- (void)webView:(WKWebView*)w didFailNavigation:(WKNavigation*)n withError:(NSError*)e { (void)w; (void)n; (void)e; self.failed = YES; self.done = YES; }
- (void)webView:(WKWebView*)w didFailProvisionalNavigation:(WKNavigation*)n withError:(NSError*)e { (void)w; (void)n; (void)e; self.failed = YES; self.done = YES; }
@end

// told when the print operation has finished
@interface MarkPdfPrinted : NSObject
@property (nonatomic) BOOL done;
@property (nonatomic) BOOL ok;
- (void)printOperationDidRun:(NSPrintOperation*)op success:(BOOL)success contextInfo:(void*)info;
@end
@implementation MarkPdfPrinted
- (void)printOperationDidRun:(NSPrintOperation*)op success:(BOOL)success contextInfo:(void*)info { (void)op; (void)info; self.ok = success; self.done = YES; }
@end

namespace mark {

bool pdfAvailable() { return true; }

// lets the run loop work (WebKit loads and lays out on the main thread) until done() or the time is up
template <class F> static bool spinUntil(F done, double seconds) {
    NSDate* until = [NSDate dateWithTimeIntervalSinceNow: seconds];
    while (!done()) {
        if ([until timeIntervalSinceNow] <= 0) return false;
        [[NSRunLoop currentRunLoop] runMode: NSDefaultRunLoopMode beforeDate: [NSDate dateWithTimeIntervalSinceNow: 0.02]];
    }
    return true;
}

bool htmlToPdf(const juce::String& html, int paper, double marginMm, juce::MemoryBlock& out, juce::String& error) {
    static bool busy = false;   // the run loop turns while we wait: a second call from inside must not start
    if (busy) { error = N("A PDF is being written."); return false; }
    busy = true;
    bool ok = false;
    @autoreleasepool {
        const double pw = paper == 1 ? 612.0 : 595.2756, ph = paper == 1 ? 792.0 : 841.8898;   // points
        const double m = marginMm * 72.0 / 25.4;
        const juce::File tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("mark_sheet", ".pdf");

        WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
        WKWebView* web = [[WKWebView alloc] initWithFrame: NSMakeRect(0, 0, pw - 2 * m, ph - 2 * m) configuration: cfg];
        MarkPdfLoad* load = [[MarkPdfLoad alloc] init];
        web.navigationDelegate = load;
        // a window that is never shown: printing wants the view inside one
        NSWindow* win = [[NSWindow alloc] initWithContentRect: NSMakeRect(-20000, -20000, pw, ph) styleMask: NSWindowStyleMaskBorderless
                                                      backing: NSBackingStoreBuffered defer: NO];
        win.releasedWhenClosed = NO;
        win.contentView = web;
        [web loadHTMLString: [NSString stringWithUTF8String: html.toRawUTF8()] baseURL: nil];

        if (!spinUntil([&] { return (bool) load.done; }, 20.0) || load.failed) {
            error = N("The sheet could not be laid out for the PDF.");
        } else {
            spinUntil([] { return false; }, 0.25);   // web fonts and images (data URLs) settle

            NSPrintInfo* pi = [[NSPrintInfo alloc] initWithDictionary: @{}];
            pi.paperSize = NSMakeSize(pw, ph);
            pi.orientation = NSPaperOrientationPortrait;
            pi.topMargin = pi.bottomMargin = pi.leftMargin = pi.rightMargin = m;
            pi.horizontalPagination = NSPrintingPaginationModeFit;
            pi.verticalPagination = NSPrintingPaginationModeAutomatic;
            pi.horizontallyCentered = NO;
            pi.verticallyCentered = NO;
            pi.jobDisposition = NSPrintSaveJob;
            [pi.dictionary setObject: [NSURL fileURLWithPath: [NSString stringWithUTF8String: tmp.getFullPathName().toRawUTF8()]] forKey: NSPrintJobSavingURL];

            NSPrintOperation* op = [web printOperationWithPrintInfo: pi];
            op.showsPrintPanel = NO;
            op.showsProgressPanel = NO;
            op.view.frame = web.bounds;   // without a frame WebKit prints blank pages
            MarkPdfPrinted* printed = [[MarkPdfPrinted alloc] init];
            [op runOperationModalForWindow: win delegate: printed didRunSelector: @selector(printOperationDidRun:success:contextInfo:) contextInfo: nullptr];
            if (!spinUntil([&] { return (bool) printed.done; }, 30.0) || !printed.ok) error = N("Printing the PDF failed.");
            else if (!tmp.existsAsFile() || !tmp.loadFileAsData(out) || out.getSize() < 100) error = N("The PDF came out empty.");
            else ok = true;
            [printed release];
            [pi release];
        }
        tmp.deleteFile();
        web.navigationDelegate = nil;
        [win close];
        [win release];
        [load release];
        [web release];
        [cfg release];
    }
    busy = false;
    return ok;
}

bool pdfToImages(const juce::MemoryBlock& pdf, float pixelsPerPoint, std::vector<juce::Image>& pages) {
    pages.clear();
    CGDataProviderRef prov = CGDataProviderCreateWithData(nullptr, pdf.getData(), pdf.getSize(), nullptr);
    if (prov == nullptr) return false;
    CGPDFDocumentRef doc = CGPDFDocumentCreateWithProvider(prov);
    CGDataProviderRelease(prov);
    if (doc == nullptr) return false;
    const size_t n = CGPDFDocumentGetNumberOfPages(doc);
    CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
    for (size_t i = 1; i <= n && i <= 20; ++i) {
        CGPDFPageRef page = CGPDFDocumentGetPage(doc, i);
        const CGRect box = CGPDFPageGetBoxRect(page, kCGPDFMediaBox);
        const int w = (int) std::ceil(box.size.width * pixelsPerPoint), h = (int) std::ceil(box.size.height * pixelsPerPoint);
        juce::Image img(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        {
            juce::Image::BitmapData bd(img, juce::Image::BitmapData::readWrite);
            CGContextRef ctx = CGBitmapContextCreate(bd.data, (size_t) w, (size_t) h, 8, (size_t) bd.lineStride, rgb,
                                                     (uint32_t) kCGImageAlphaPremultipliedFirst | (uint32_t) kCGBitmapByteOrder32Little);
            if (ctx != nullptr) {
                CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
                CGContextFillRect(ctx, CGRectMake(0, 0, w, h));
                CGContextScaleCTM(ctx, pixelsPerPoint, pixelsPerPoint);
                CGContextDrawPDFPage(ctx, page);
                CGContextRelease(ctx);
            }
        }
        pages.push_back(img);
    }
    CGColorSpaceRelease(rgb);
    CGPDFDocumentRelease(doc);
    return !pages.empty();
}

} // namespace mark
