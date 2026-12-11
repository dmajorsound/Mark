// What the picture shows and what the sound is: the system's own recognisers on this computer (nothing leaves it).
//   picture: Vision's image classification (macOS 10.15 and later), one frame every second
//   sound:   SoundAnalysis' built-in sound classifier (macOS 12 and later), windows of about one second
// The core (Scene.cpp) compares both; MARK only sets hints from it.
#include "SceneAI.h"
#include "Media.h"
#include "I18n.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <AVFoundation/AVFoundation.h>
#import <Vision/Vision.h>
#import <SoundAnalysis/SoundAnalysis.h>

// collects the sound classifier's results (it calls from its own queue)
API_AVAILABLE(macos(10.15))
@interface MarkSoundObserver : NSObject <SNResultsObserving> {
@public
    std::vector<mark::SoundWindow>* out;
    std::mutex* lock;
}
@end

@implementation MarkSoundObserver
- (void)request:(id<SNRequest>)request didProduceResult:(id<SNResult>)result {
    if (![(NSObject*)result isKindOfClass: [SNClassificationResult class]]) return;
    SNClassificationResult* r = (SNClassificationResult*)result;
    mark::SoundWindow w;
    w.start = CMTimeGetSeconds(r.timeRange.start);
    w.end = w.start + CMTimeGetSeconds(r.timeRange.duration);
    for (SNClassification* c in r.classifications) {
        if (c.confidence < 0.2) continue;   // (sorted: the most likely first)
        w.labels.push_back({ std::string([c.identifier UTF8String]), (float)c.confidence });
        if (w.labels.size() >= 5) break;
    }
    std::lock_guard<std::mutex> g(*lock);
    out->push_back(std::move(w));
}
- (void)request:(id<SNRequest>)request didFailWithError:(NSError*)error {}
- (void)requestDidComplete:(id<SNRequest>)request {}
@end

namespace mark::sceneai {

bool available() {
    if (@available(macOS 12.0, *)) return true;
    return false;
}

bool pictureLabels(const std::string& videoPath, std::vector<SceneFrame>& out, std::string& error, const std::atomic<bool>* cancel, double everySec) {
    out.clear();
    VideoReader rd;
    if (!rd.open(videoPath, error)) return false;
    const VideoInfo& vi = rd.info();
    if (vi.duration <= 0) { error = N("The video has no frames."); return false; }
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    VideoFrame f;
    for (double t = 0.0; t < std::min(vi.duration, 900.0); t += everySec) {
        if (cancel != nullptr && cancel->load()) { CGColorSpaceRelease(space); error = N("Stopped."); return false; }
        if (!rd.frameAt(t + 0.02, 384, 384, f) || f.bgra.empty() || f.width <= 0 || f.height <= 0) continue;
        @autoreleasepool {
            // the frame as a picture for Vision (BGRA, 8 bit)
            CGContextRef ctx = CGBitmapContextCreate(f.bgra.data(), (size_t)f.width, (size_t)f.height, 8, (size_t)f.width * 4, space,
                                                     kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
            if (ctx == nullptr) continue;
            CGImageRef img = CGBitmapContextCreateImage(ctx);
            CGContextRelease(ctx);
            if (img == nullptr) continue;
            VNImageRequestHandler* handler = [[[VNImageRequestHandler alloc] initWithCGImage: img options: @{}] autorelease];
            VNClassifyImageRequest* req = [[[VNClassifyImageRequest alloc] init] autorelease];
            NSError* err = nil;
            SceneFrame frame; frame.time = t;
            if ([handler performRequests: @[ req ] error: &err]) {
                for (VNClassificationObservation* o in req.results) {
                    if (o.confidence < 0.1f) continue;
                    frame.labels.push_back({ std::string([o.identifier UTF8String]), (float)o.confidence });
                    if (frame.labels.size() >= 20) break;
                }
            }
            CGImageRelease(img);
            out.push_back(std::move(frame));
        }
    }
    CGColorSpaceRelease(space);
    if (out.empty()) { error = N("No frames could be read."); return false; }
    return true;
}

bool soundLabels(const Audio& audio, std::vector<SoundWindow>& out, std::string& error, const std::atomic<bool>* cancel) {
    out.clear();
    if (audio.length() <= 0 || audio.sampleRate <= 0) { error = N("No sound to recognise."); return false; }
    if (@available(macOS 12.0, *)) {
        @autoreleasepool {
            NSError* err = nil;
            SNClassifySoundRequest* req = [[[SNClassifySoundRequest alloc] initWithClassifierIdentifier: SNClassifierIdentifierVersion1 error: &err] autorelease];
            if (req == nil) { error = N("The sound recognition is not available on this Mac."); return false; }
            AVAudioFormat* fmt = [[[AVAudioFormat alloc] initWithCommonFormat: AVAudioPCMFormatFloat32 sampleRate: audio.sampleRate channels: 1 interleaved: NO] autorelease];
            SNAudioStreamAnalyzer* an = [[[SNAudioStreamAnalyzer alloc] initWithFormat: fmt] autorelease];
            std::mutex lock;
            MarkSoundObserver* obs = [[[MarkSoundObserver alloc] init] autorelease];
            obs->out = &out; obs->lock = &lock;
            if (![an addRequest: req withObserver: obs error: &err]) { error = N("The sound recognition could not start."); return false; }
            // the mono mix (without the LFE of a 5.1), in blocks
            std::vector<int> use;
            for (int c = 0; c < audio.channels(); ++c) if (!(audio.channels() >= 6 && c == 3)) use.push_back(c);
            const int64_t n = audio.length();
            const AVAudioFrameCount block = 16384;
            for (int64_t pos = 0; pos < n; pos += block) {
                if (cancel != nullptr && cancel->load()) { [an completeAnalysis]; error = N("Stopped."); return false; }
                const AVAudioFrameCount len = (AVAudioFrameCount)std::min<int64_t>(block, n - pos);
                AVAudioPCMBuffer* buf = [[[AVAudioPCMBuffer alloc] initWithPCMFormat: fmt frameCapacity: len] autorelease];
                buf.frameLength = len;
                float* d = buf.floatChannelData[0];
                std::memset(d, 0, sizeof(float) * len);
                const float g = use.empty() ? 0.0f : 1.0f / (float)use.size();
                for (int c : use) { const float* x = audio.ch[(size_t)c].data() + pos; for (AVAudioFrameCount i = 0; i < len; ++i) d[i] += x[i] * g; }
                [an analyzeAudioBuffer: buf atAudioFramePosition: (AVAudioFramePosition)pos];
            }
            [an completeAnalysis];   // waits until every result is in
            std::lock_guard<std::mutex> g(lock);
            std::sort(out.begin(), out.end(), [](const SoundWindow& a, const SoundWindow& b) { return a.start < b.start; });
            return true;
        }
    }
    error = N("The sound recognition needs macOS 12 or later.");
    return false;
}

} // namespace mark::sceneai
