#include "I18n.h"   // N(): the error texts are translated where they are shown
#include "Media.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#if MARK_HAS_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#endif

namespace mark {

#if MARK_HAS_FFMPEG

bool mediaAvailable() { return avcodec_find_decoder(AV_CODEC_ID_DOLBY_E) != nullptr; }
std::string mediaVersion() { return std::string("FFmpeg ") + av_version_info(); }

// ---------------------------------------------------------------------------------------------------------------------
// Dolby E
bool decodeDolbyE(const Audio& carrier, int pair, int bits, DolbyEStream& out, std::string& error, const std::atomic<bool>* cancel) {
    out = DolbyEStream();
    const auto bursts = extractSmpte337(carrier, pair, bits);
    if (bursts.empty()) { error = N("No Dolby E frames found."); return false; }
    DolbyEHeader h;
    for (const auto& b : bursts) { h = parseDolbyEHeader(b.payload.data(), b.payload.size()); if (h.ok) break; }
    if (!h.ok) { error = N("The Dolby E frame headers cannot be read."); return false; }
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_DOLBY_E);
    if (!codec) { error = N("This build of MARK has no Dolby E decoder."); return false; }
    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    if (!ctx || avcodec_open2(ctx, codec, nullptr) < 0) { avcodec_free_context(&ctx); error = N("The Dolby E decoder could not start."); return false; }
    AVPacket* pkt = av_packet_alloc();
    AVFrame* fr = av_frame_alloc();

    // Decoded frame by frame and resampled on the way (the decoder runs at 1792 samples per video frame, 44.8 kHz at
    // 25 fps) straight onto the carrier's time line: no copy of the whole programme in between. (0.5.0 resampled the
    // whole file in one call; on a long master that call failed and the result was silence without an error.)
    const int nch = h.channels;
    const int frameSamples = 1792;
    const double fs = carrier.sampleRate;
    const double period = fs / h.frameRate;   // carrier samples per video frame
    DolbyEInfo& info = out.info;
    const int64_t len = carrier.length();
    const int64_t off = bursts.front().sample;   // frame 0 at the first burst
    out.all.sampleRate = fs;
    out.all.bitsPerSample = 24;
    out.all.tcStartSec = carrier.tcStartSec;
    try { out.all.ch.assign((size_t)nch, std::vector<float>((size_t)len, 0.0f)); }
    catch (const std::bad_alloc&) {
        av_frame_free(&fr); av_packet_free(&pkt); avcodec_free_context(&ctx);
        error = N("Not enough memory for the decoded Dolby E audio."); return false;
    }
    AVChannelLayout lay;
    av_channel_layout_default(&lay, nch);
    SwrContext* swr = nullptr;
    if (swr_alloc_set_opts2(&swr, &lay, AV_SAMPLE_FMT_FLTP, (int)std::lround(fs), &lay, AV_SAMPLE_FMT_FLTP, h.sampleRate, 0, nullptr) < 0 || swr_init(swr) < 0) {
        swr_free(&swr); av_channel_layout_uninit(&lay);
        av_frame_free(&fr); av_packet_free(&pkt); avcodec_free_context(&ctx);
        error = N("Resampling the Dolby E audio failed."); return false;
    }
    int64_t cursor = off;            // where the next resampled sample goes
    bool swrFailed = false;
    std::vector<std::vector<float>> tmp((size_t)nch, std::vector<float>(8192));
    std::vector<uint8_t*> o((size_t)nch);
    // pushes one decoded frame (or nullptr: a silent one) through the resampler onto the time line
    auto push = [&](const float* const* in, int n) {
        for (int c = 0; c < nch; ++c) o[(size_t)c] = (uint8_t*)tmp[(size_t)c].data();
        const int got = swr_convert(swr, o.data(), 8192, (const uint8_t**)in, n);
        if (got < 0) { swrFailed = true; return; }
        for (int c = 0; c < nch; ++c) {
            const int64_t k = std::min<int64_t>(got, len - cursor);
            if (k > 0) std::copy(tmp[(size_t)c].begin(), tmp[(size_t)c].begin() + k, out.all.ch[(size_t)c].begin() + cursor);
        }
        cursor += got;
    };
    std::vector<float> zeros((size_t)frameSamples, 0.0f);
    std::vector<const float*> zin((size_t)nch, zeros.data());
    bool lastBad = false;
    auto silentFrame = [&](double atSample) {
        push(zin.data(), frameSamples);
        ++info.badFrames;
        if (!lastBad) info.badTimes.push_back(atSample / fs);
        lastBad = true;
    };
    std::vector<const float*> in((size_t)nch);
    for (size_t k = 0; k < bursts.size(); ++k) {
        if (cancel && cancel->load()) break;
        const auto& b = bursts[k];
        if (k > 0) {   // frames missing between two bursts (an edit, a gap): keep the time line
            const int gap = (int)std::lround((double)(b.sample - bursts[k - 1].sample) / period) - 1;
            for (int g = 0; g < std::min(gap, 100000); ++g) silentFrame((double)bursts[k - 1].sample + period * (g + 1));
        }
        bool ok = false;
        if (av_new_packet(pkt, (int)b.payload.size()) == 0) {
            std::memcpy(pkt->data, b.payload.data(), b.payload.size());
            if (avcodec_send_packet(ctx, pkt) >= 0 && avcodec_receive_frame(ctx, fr) >= 0 && fr->nb_samples > 0) {
                const int got = fr->ch_layout.nb_channels;
                for (int c = 0; c < nch; ++c) in[(size_t)c] = c < got ? (const float*)fr->extended_data[c] : zeros.data();
                push(in.data(), std::min(fr->nb_samples, frameSamples));
                ok = true;
                av_frame_unref(fr);
            }
            av_packet_unref(pkt);
        }
        if (ok) { ++info.frames; lastBad = false; }
        else silentFrame((double)b.sample);
        if (swrFailed) break;
    }
    if (!swrFailed) push(nullptr, 0);   // the resampler's tail
    swr_free(&swr);
    av_channel_layout_uninit(&lay);
    av_frame_free(&fr);
    av_packet_free(&pkt);
    avcodec_free_context(&ctx);
    if (swrFailed) { error = N("Resampling the Dolby E audio failed."); return false; }
    if (info.frames == 0) { error = N("No Dolby E frame could be decoded."); return false; }

    info.decoded = true;
    info.config = dolbyEConfigName(h.progConf);
    info.pair = pair; info.bits = bits; info.frameRate = h.frameRate;
    int first = 0;
    for (int s : dolbyEProgrammeSizes(h.progConf)) {
        out.firstChannel.push_back(first); out.size.push_back(s);
        info.programmes.push_back(dolbyEProgrammeName(s));
        first += s;
    }
    out.all.dolbyE = info;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// picture reference
static double parseTc(const char* s, double fps) {
    if (!s || fps <= 0) return -1.0;
    int h = 0, m = 0, sec = 0, f = 0; char sep = ':';
    if (std::sscanf(s, "%d:%d:%d%c%d", &h, &m, &sec, &sep, &f) != 5) return -1.0;
    const int nom = (int)std::lround(fps);
    int64_t frames = ((int64_t)h * 3600 + m * 60 + sec) * nom + f;
    if (sep == ';' || sep == '.') {   // drop frame: 2 (4 at 59.94) labels dropped each minute except every tenth
        const int drop = nom / 30 * 2;
        const int64_t mins = (int64_t)h * 60 + m;
        frames -= drop * (mins - mins / 10);
    }
    return (double)frames / fps;
}

struct VideoReader::Impl {
    AVFormatContext* fmt = nullptr;
    AVCodecContext* dec = nullptr;
    int stream = -1;
    AVRational tb { 1, 1 };
    int64_t start = 0;
    VideoInfo info;
    AVPacket* pkt = nullptr;
    AVFrame* cur = nullptr;      // the frame on screen
    AVFrame* next = nullptr;     // decoded, not yet due
    bool hasCur = false, hasNext = false, eof = false;
    SwsContext* sws = nullptr;
    int lastW = 0, lastH = 0; double lastT = -1e9;

    ~Impl() {
        sws_freeContext(sws);
        av_frame_free(&cur); av_frame_free(&next); av_packet_free(&pkt);
        avcodec_free_context(&dec);
        if (fmt) avformat_close_input(&fmt);
    }
    double timeOf(const AVFrame* f) const {
        int64_t ts = f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts;
        if (ts == AV_NOPTS_VALUE) return 0.0;
        return (double)(ts - start) * av_q2d(tb);
    }
    // the next decoded frame into `next`
    bool decodeNext() {
        while (true) {
            const int r = avcodec_receive_frame(dec, next);
            if (r == 0) return true;
            if (r == AVERROR_EOF) { eof = true; return false; }
            // needs input
            int rd;
            while ((rd = av_read_frame(fmt, pkt)) >= 0 && pkt->stream_index != stream) av_packet_unref(pkt);
            if (rd < 0) avcodec_send_packet(dec, nullptr);   // flush
            else { avcodec_send_packet(dec, pkt); av_packet_unref(pkt); }
        }
    }
    void seek(double t) {
        const int64_t ts = start + (int64_t)std::floor(std::max(0.0, t) / av_q2d(tb));
        av_seek_frame(fmt, stream, ts, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(dec);
        hasCur = hasNext = eof = false;
        lastT = -1e9;
    }
};

VideoReader::VideoReader() : impl(std::make_unique<Impl>()) {}
VideoReader::~VideoReader() = default;
const VideoInfo& VideoReader::info() const { return impl->info; }

bool VideoReader::open(const std::string& path, std::string& error) {
    auto& I = *impl;
    if (avformat_open_input(&I.fmt, path.c_str(), nullptr, nullptr) < 0) { error = N("The video cannot be opened."); return false; }
    if (avformat_find_stream_info(I.fmt, nullptr) < 0) { error = N("The video cannot be read."); return false; }
    const AVCodec* codec = nullptr;
    I.stream = av_find_best_stream(I.fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (I.stream < 0 || !codec) { error = N("No picture in this file (or a video codec MARK cannot decode)."); return false; }
    AVStream* st = I.fmt->streams[I.stream];
    I.dec = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(I.dec, st->codecpar);
    I.dec->thread_count = 0;
    if (avcodec_open2(I.dec, codec, nullptr) < 0) { error = N("The video decoder could not start."); return false; }
    I.tb = st->time_base;
    I.start = st->start_time != AV_NOPTS_VALUE ? st->start_time : 0;
    I.pkt = av_packet_alloc(); I.cur = av_frame_alloc(); I.next = av_frame_alloc();
    auto& v = I.info;
    const AVRational fr = av_guess_frame_rate(I.fmt, st, nullptr);
    v.frameRate = fr.num > 0 && fr.den > 0 ? av_q2d(fr) : 25.0;
    v.width = st->codecpar->width; v.height = st->codecpar->height;
    v.codec = codec->name;
    if (st->duration != AV_NOPTS_VALUE) v.duration = (double)st->duration * av_q2d(st->time_base);
    else if (I.fmt->duration != AV_NOPTS_VALUE) v.duration = (double)I.fmt->duration / AV_TIME_BASE;
    const AVDictionaryEntry* tc = av_dict_get(st->metadata, "timecode", nullptr, 0);
    if (!tc) tc = av_dict_get(I.fmt->metadata, "timecode", nullptr, 0);
    if (!tc) for (unsigned i = 0; i < I.fmt->nb_streams && !tc; ++i) tc = av_dict_get(I.fmt->streams[i]->metadata, "timecode", nullptr, 0);
    if (tc) { v.tcString = tc->value; v.tcStart = parseTc(tc->value, v.frameRate); }
    return true;
}

bool VideoReader::frameAt(double t, int maxW, int maxH, VideoFrame& out) {
    auto& I = *impl;
    if (!I.dec) return false;
    const double fd = 1.0 / std::max(1.0, I.info.frameRate);
    if (!I.hasCur || t < I.timeOf(I.cur) - 1e-6 || t > I.timeOf(I.cur) + 2.0) I.seek(t);
    while (true) {
        if (!I.hasNext) { if (I.eof || !I.decodeNext()) break; I.hasNext = true; }
        if (I.timeOf(I.next) <= t + fd * 0.01) { std::swap(I.cur, I.next); av_frame_unref(I.next); I.hasCur = true; I.hasNext = false; }
        else break;
    }
    if (!I.hasCur && I.hasNext) { std::swap(I.cur, I.next); I.hasCur = true; I.hasNext = false; }
    if (!I.hasCur) return false;
    const double ft = I.timeOf(I.cur);
    // scale to fit (aspect kept, sample aspect ratio applied)
    double dispW = I.cur->width;
    if (I.cur->sample_aspect_ratio.num > 0 && I.cur->sample_aspect_ratio.den > 0) dispW *= av_q2d(I.cur->sample_aspect_ratio);
    const double sc = std::min((double)maxW / dispW, (double)maxH / I.cur->height);
    const int w = std::max(2, (int)std::lround(dispW * std::min(1.0, sc))) & ~1;
    const int hgt = std::max(2, (int)std::lround(I.cur->height * std::min(1.0, sc))) & ~1;
    if (ft == I.lastT && w == I.lastW && hgt == I.lastH && out.width == w && out.height == hgt && !out.bgra.empty()) { out.time = ft; return true; }
    I.sws = sws_getCachedContext(I.sws, I.cur->width, I.cur->height, (AVPixelFormat)I.cur->format, w, hgt, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!I.sws) return false;
    out.width = w; out.height = hgt; out.time = ft;
    out.bgra.resize((size_t)w * hgt * 4);
    uint8_t* dst[4] = { out.bgra.data(), nullptr, nullptr, nullptr };
    int ls[4] = { w * 4, 0, 0, 0 };
    sws_scale(I.sws, I.cur->data, I.cur->linesize, 0, I.cur->height, dst, ls);
    I.lastT = ft; I.lastW = w; I.lastH = hgt;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// the audio track of a video file
bool decodeAudioTrack(const std::string& path, Audio& out, std::string& error, const std::atomic<bool>* cancel) {
    out = Audio();
    AVFormatContext* fc = nullptr;
    if (avformat_open_input(&fc, path.c_str(), nullptr, nullptr) < 0) { error = N("The file cannot be opened."); return false; }
    bool ok = false;
    AVCodecContext* cc = nullptr; SwrContext* swr = nullptr; AVPacket* pkt = av_packet_alloc(); AVFrame* fr = av_frame_alloc();
    do {
        if (avformat_find_stream_info(fc, nullptr) < 0) { error = N("The file cannot be read."); break; }
        const int si = av_find_best_stream(fc, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        if (si < 0) { error = N("The video has no audio track."); break; }
        AVStream* st = fc->streams[si];
        const AVCodec* codec = avcodec_find_decoder(st->codecpar->codec_id);
        if (codec == nullptr) { error = N("MARK cannot decode the audio track of this video (PCM and AAC work)."); break; }
        cc = avcodec_alloc_context3(codec);
        if (cc == nullptr || avcodec_parameters_to_context(cc, st->codecpar) < 0 || avcodec_open2(cc, codec, nullptr) < 0) { error = N("The audio track cannot be decoded."); break; }
        const int nch = cc->ch_layout.nb_channels, rate = cc->sample_rate;
        if (nch <= 0 || nch > 16 || rate <= 0) { error = N("The audio track cannot be decoded."); break; }
        AVChannelLayout lay; av_channel_layout_default(&lay, nch);
        AVChannelLayout in = cc->ch_layout;
        if (in.order == AV_CHANNEL_ORDER_UNSPEC) in = lay;
        if (swr_alloc_set_opts2(&swr, &lay, AV_SAMPLE_FMT_FLTP, rate, &in, cc->sample_fmt, rate, 0, nullptr) < 0 || swr_init(swr) < 0) { error = N("The audio track cannot be decoded."); break; }
        out.sampleRate = rate;
        out.bitsPerSample = st->codecpar->bits_per_raw_sample > 0 ? st->codecpar->bits_per_raw_sample : (st->codecpar->bits_per_coded_sample > 0 && codec->id != AV_CODEC_ID_AAC ? st->codecpar->bits_per_coded_sample : 0);
        out.lossy = codec->id == AV_CODEC_ID_AAC;
        out.ch.assign((size_t)nch, {});
        std::vector<std::vector<float>> buf((size_t)nch);
        auto take = [&](AVFrame* f) {
            const int cap = f != nullptr ? f->nb_samples + 64 : 4096;
            std::vector<uint8_t*> o((size_t)nch);
            for (int c = 0; c < nch; ++c) { buf[(size_t)c].resize((size_t)cap); o[(size_t)c] = (uint8_t*)buf[(size_t)c].data(); }
            const int got = swr_convert(swr, o.data(), cap, f != nullptr ? (const uint8_t**)f->extended_data : nullptr, f != nullptr ? f->nb_samples : 0);
            for (int c = 0; c < nch && got > 0; ++c) out.ch[(size_t)c].insert(out.ch[(size_t)c].end(), buf[(size_t)c].begin(), buf[(size_t)c].begin() + got);
        };
        bool stopped = false;
        while (av_read_frame(fc, pkt) >= 0) {
            if (cancel != nullptr && cancel->load()) { stopped = true; av_packet_unref(pkt); break; }
            if (pkt->stream_index == si && avcodec_send_packet(cc, pkt) >= 0)
                while (avcodec_receive_frame(cc, fr) >= 0) { take(fr); av_frame_unref(fr); }
            av_packet_unref(pkt);
        }
        if (stopped) { error = N("Stopped."); break; }
        avcodec_send_packet(cc, nullptr);
        while (avcodec_receive_frame(cc, fr) >= 0) { take(fr); av_frame_unref(fr); }
        take(nullptr);
        av_channel_layout_uninit(&lay);
        if (out.length() == 0) { error = N("The audio track is empty."); break; }
        ok = true;
    } while (false);
    av_frame_free(&fr); av_packet_free(&pkt);
    if (swr != nullptr) swr_free(&swr);
    if (cc != nullptr) avcodec_free_context(&cc);
    avformat_close_input(&fc);
    return ok;
}

// the picture, frame by frame and very small: mean brightness and mean change (Rec. 601 luma from BGRA)
bool readPictureTrack(const std::string& path, PictureTrack& out, std::string& error, const std::atomic<bool>* cancel, double maxSeconds) {
    out = PictureTrack();
    VideoReader rd;
    if (!rd.open(path, error)) return false;
    const VideoInfo& vi = rd.info();
    if (vi.frameRate <= 0 || vi.duration <= 0) { error = N("The video has no frame rate."); return false; }
    out.fps = vi.frameRate;
    const int n = (int)std::floor(std::min(vi.duration, maxSeconds) * vi.frameRate);
    std::vector<uint8_t> prev, cur;
    VideoFrame f;
    for (int i = 0; i < n; ++i) {
        if (cancel != nullptr && cancel->load()) { error = N("Stopped."); return false; }
        if (!rd.frameAt(((double)i + 0.5) / vi.frameRate, 64, 36, f) || f.bgra.empty()) { out.luma.push_back(out.luma.empty() ? 0.0f : out.luma.back()); out.diff.push_back(0.0f); out.motion.push_back(0.0f); continue; }
        const size_t px = f.bgra.size() / 4;
        cur.resize(px);
        double sum = 0, d = 0;
        double part[12] = {}; int partPx[12] = {};   // the change in 4 x 3 parts of the frame (the movement)
        const int w = std::max(1, f.width), h = std::max(1, (int)(px / (size_t)w));
        for (size_t k = 0; k < px; ++k) {
            const int y = (114 * f.bgra[k * 4] + 587 * f.bgra[k * 4 + 1] + 299 * f.bgra[k * 4 + 2]) / 1000;
            cur[k] = (uint8_t)y; sum += y;
            if (prev.size() == px) {
                const int dy = std::abs(y - (int)prev[k]);
                d += dy;
                const int col = std::min(3, (int)(k % (size_t)w) * 4 / w), row = std::min(2, (int)(k / (size_t)w) * 3 / h);
                part[row * 4 + col] += dy; ++partPx[row * 4 + col];
            }
        }
        float most = 0.0f;
        for (int q = 0; q < 12; ++q) if (partPx[q] > 0) most = std::max(most, (float)(part[q] / partPx[q]));
        out.luma.push_back((float)(sum / (double)std::max<size_t>(1, px)));
        out.diff.push_back(prev.size() == px ? (float)(d / (double)px) : 0.0f);
        out.motion.push_back(most);
        prev.swap(cur);
    }
    if (out.luma.empty()) { error = N("No frames could be read."); return false; }
    return true;
}

#else   // ---- no FFmpeg in this build ----

bool mediaAvailable() { return false; }
std::string mediaVersion() { return {}; }
bool decodeDolbyE(const Audio&, int, int, DolbyEStream& out, std::string& error, const std::atomic<bool>*) {
    out = DolbyEStream(); error = N("This build of MARK has no Dolby E decoder."); return false;
}
struct VideoReader::Impl { VideoInfo info; };
VideoReader::VideoReader() : impl(std::make_unique<Impl>()) {}
VideoReader::~VideoReader() = default;
const VideoInfo& VideoReader::info() const { return impl->info; }
bool VideoReader::open(const std::string&, std::string& error) { error = N("This build of MARK cannot play video."); return false; }
bool VideoReader::frameAt(double, int, int, VideoFrame&) { return false; }
bool decodeAudioTrack(const std::string&, Audio&, std::string& error, const std::atomic<bool>*) { error = N("This build of MARK cannot read video files."); return false; }
bool readPictureTrack(const std::string&, PictureTrack&, std::string& error, const std::atomic<bool>*, double) { error = N("This build of MARK cannot play video."); return false; }

#endif

} // namespace mark
