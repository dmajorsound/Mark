// HTML -> PDF on the Mac: an off-screen WebKit view loads the sheet, then AppKit prints it into a PDF file
// (paged at the paper size, fonts embedded). The same PDF, drawn into images, is the preview in the settings.
#include "Pdf.h"
#include "I18n.h"   // N(): translated where the error is shown
#include <cmath>
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>
#import <CoreText/CoreText.h>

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


// WebKit has no @page footer boxes: the footer text (left) and "page / pages" (right) are drawn onto each page afterwards
static bool stampFooter(const juce::MemoryBlock& in, const juce::String& text, double marginPt, juce::MemoryBlock& out) {
    CGDataProviderRef prov = CGDataProviderCreateWithData(nullptr, in.getData(), in.getSize(), nullptr);
    if (prov == nullptr) return false;
    CGPDFDocumentRef doc = CGPDFDocumentCreateWithProvider(prov);
    CGDataProviderRelease(prov);
    if (doc == nullptr) return false;
    NSMutableData* data = [NSMutableData data];
    CGDataConsumerRef cons = CGDataConsumerCreateWithCFData((CFMutableDataRef) data);
    CGContextRef ctx = CGPDFContextCreate(cons, nullptr, nullptr);
    CGDataConsumerRelease(cons);
    if (ctx == nullptr) { CGPDFDocumentRelease(doc); return false; }
    CTFontRef font = CTFontCreateWithName(CFSTR("Helvetica"), 8.0, nullptr);   // i18n: no
    const CGFloat grey[4] = { 0.35f, 0.38f, 0.41f, 1.0f };
    CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
    CGColorRef col = CGColorCreate(rgb, grey);
    CGColorSpaceRelease(rgb);
    NSDictionary* attrs = @{ (id) kCTFontAttributeName: (id) font, (id) kCTForegroundColorAttributeName: (id) col };
    const size_t n = CGPDFDocumentGetNumberOfPages(doc);
    for (size_t i = 1; i <= n; ++i) {
        CGPDFPageRef page = CGPDFDocumentGetPage(doc, i);
        CGRect box = CGPDFPageGetBoxRect(page, kCGPDFMediaBox);
        CGContextBeginPage(ctx, &box);
        CGContextDrawPDFPage(ctx, page);
        const double y = marginPt * 0.45;
        CTLineRef l = CTLineCreateWithAttributedString((CFAttributedStringRef) [[[NSAttributedString alloc] initWithString: [NSString stringWithUTF8String: text.toRawUTF8()] attributes: attrs] autorelease]);
        CGContextSetTextPosition(ctx, box.origin.x + marginPt, box.origin.y + y);
        CTLineDraw(l, ctx);
        CFRelease(l);
        NSString* pg = [NSString stringWithFormat: @"%zu / %zu", i, n];
        CTLineRef r = CTLineCreateWithAttributedString((CFAttributedStringRef) [[[NSAttributedString alloc] initWithString: pg attributes: attrs] autorelease]);
        const double w = CTLineGetTypographicBounds(r, nullptr, nullptr, nullptr);
        CGContextSetTextPosition(ctx, box.origin.x + box.size.width - marginPt - w, box.origin.y + y);
        CTLineDraw(r, ctx);
        CFRelease(r);
        CGContextEndPage(ctx);
    }
    CGPDFContextClose(ctx);
    CGContextRelease(ctx);
    CGColorRelease(col);
    CFRelease(font);
    CGPDFDocumentRelease(doc);
    if ([data length] < 100) return false;
    out.replaceAll([data bytes], [data length]);
    return true;
}

// the footer text the sheet carries in <meta name="mark-footer" content="...">, entities undone
static juce::String footerFromHtml(const juce::String& html) {
    const int a = html.indexOf("<meta name=\"mark-footer\" content=\"");
    if (a < 0) return {};
    const int s = html.indexOf(a, "content=\"") + 9, e = html.indexOf(s, "\"");   // i18n: no
    if (e < 0) return {};
    return html.substring(s, e).replace("&quot;", "\"").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&");   // i18n: no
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
            else {
                ok = true;
                const juce::String ft = footerFromHtml(html);
                juce::MemoryBlock stamped;
                if (ft.isNotEmpty() && stampFooter(out, ft, m, stamped)) out = stamped;   // keeps the plain PDF if stamping fails
            }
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
