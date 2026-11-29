#include "Media.h"
#include <algorithm>
#include <cmath>
#include <cstring>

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
    if (bursts.empty()) { error = "No Dolby E frames found."; return false; }
    DolbyEHeader h;
    for (const auto& b : bursts) { h = parseDolbyEHeader(b.payload.data(), b.payload.size()); if (h.ok) break; }
    if (!h.ok) { error = "The Dolby E frame headers cannot be read."; return false; }
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_DOLBY_E);
    if (!codec) { error = "This build of MARK has no Dolby E decoder."; return false; }
    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    if (!ctx || avcodec_open2(ctx, codec, nullptr) < 0) { avcodec_free_context(&ctx); error = "The Dolby E decoder could not start."; return false; }
    AVPacket* pkt = av_packet_alloc();
    AVFrame* fr = av_frame_alloc();

    const int nch = h.channels;
    const int frameSamples = 1792;
    std::vector<std::vector<float>> dec((size_t)nch);
    for (auto& c : dec) c.reserve(bursts.size() * frameSamples);
    const double fs = carrier.sampleRate;
    const double period = fs / h.frameRate;   // carrier samples per video frame
    DolbyEInfo& info = out.info;
    bool lastBad = false;
    auto silentFrame = [&](double atSample) {
        for (auto& c : dec) c.insert(c.end(), frameSamples, 0.0f);
        ++info.badFrames;
        if (!lastBad) info.badTimes.push_back(atSample / fs);
        lastBad = true;
    };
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
                for (int c = 0; c < nch; ++c) {
                    if (c < got) { const float* src = (const float*)fr->extended_data[c]; dec[(size_t)c].insert(dec[(size_t)c].end(), src, src + fr->nb_samples); }
                    else dec[(size_t)c].insert(dec[(size_t)c].end(), (size_t)fr->nb_samples, 0.0f);
                }
                ok = true;
                av_frame_unref(fr);
            }
            av_packet_unref(pkt);
        }
        if (ok) { ++info.frames; lastBad = false; }
        else silentFrame((double)b.sample);
    }
    av_frame_free(&fr);
    av_packet_free(&pkt);
    avcodec_free_context(&ctx);
    if (info.frames == 0) { error = "No Dolby E frame could be decoded."; return false; }

    // the decoder runs at 1792 samples per video frame (44.8 kHz at 25 fps): resample to the carrier's rate
    std::vector<std::vector<float>> res((size_t)nch);
    {
        AVChannelLayout lay;
        av_channel_layout_default(&lay, nch);
        SwrContext* swr = nullptr;
        if (swr_alloc_set_opts2(&swr, &lay, AV_SAMPLE_FMT_FLTP, (int)std::lround(fs), &lay, AV_SAMPLE_FMT_FLTP, h.sampleRate, 0, nullptr) < 0 || swr_init(swr) < 0) {
            swr_free(&swr); error = "Resampling the Dolby E audio failed."; return false;
        }
        const int64_t inN = (int64_t)dec[0].size();
        const int64_t outCap = av_rescale_rnd(inN, (int64_t)std::lround(fs), h.sampleRate, AV_ROUND_UP) + 4096;
        for (auto& c : res) c.assign((size_t)outCap, 0.0f);
        std::vector<const uint8_t*> in((size_t)nch);
        std::vector<uint8_t*> o((size_t)nch);
        for (int c = 0; c < nch; ++c) { in[(size_t)c] = (const uint8_t*)dec[(size_t)c].data(); o[(size_t)c] = (uint8_t*)res[(size_t)c].data(); }
        int n1 = swr_convert(swr, o.data(), (int)outCap, in.data(), (int)inN);
        if (n1 < 0) n1 = 0;
        for (int c = 0; c < nch; ++c) o[(size_t)c] = (uint8_t*)(res[(size_t)c].data() + n1);
        int n2 = swr_convert(swr, o.data(), (int)(outCap - n1), nullptr, 0);
        if (n2 < 0) n2 = 0;
        for (auto& c : res) c.resize((size_t)(n1 + n2));
        swr_free(&swr);
        av_channel_layout_uninit(&lay);
    }

    // onto the carrier's time line: frame 0 at the first burst
    out.all.sampleRate = fs;
    out.all.bitsPerSample = 24;
    out.all.tcStartSec = carrier.tcStartSec;
    const int64_t len = carrier.length();
    const int64_t off = bursts.front().sample;
    out.all.ch.assign((size_t)nch, std::vector<float>((size_t)len, 0.0f));
    for (int c = 0; c < nch; ++c) {
        const auto& r = res[(size_t)c];
        const int64_t n = std::min<int64_t>((int64_t)r.size(), len - off);
        if (n > 0) std::copy(r.begin(), r.begin() + n, out.all.ch[(size_t)c].begin() + off);
    }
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
    if (avformat_open_input(&I.fmt, path.c_str(), nullptr, nullptr) < 0) { error = "The video cannot be opened."; return false; }
    if (avformat_find_stream_info(I.fmt, nullptr) < 0) { error = "The video cannot be read."; return false; }
    const AVCodec* codec = nullptr;
    I.stream = av_find_best_stream(I.fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (I.stream < 0 || !codec) { error = "No picture in this file (or a video codec MARK cannot decode)."; return false; }
    AVStream* st = I.fmt->streams[I.stream];
    I.dec = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(I.dec, st->codecpar);
    I.dec->thread_count = 0;
    if (avcodec_open2(I.dec, codec, nullptr) < 0) { error = "The video decoder could not start."; return false; }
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

#else   // ---- no FFmpeg in this build ----

bool mediaAvailable() { return false; }
std::string mediaVersion() { return {}; }
bool decodeDolbyE(const Audio&, int, int, DolbyEStream& out, std::string& error, const std::atomic<bool>*) {
    out = DolbyEStream(); error = "This build of MARK has no Dolby E decoder."; return false;
}
struct VideoReader::Impl { VideoInfo info; };
VideoReader::VideoReader() : impl(std::make_unique<Impl>()) {}
VideoReader::~VideoReader() = default;
const VideoInfo& VideoReader::info() const { return impl->info; }
bool VideoReader::open(const std::string&, std::string& error) { error = "This build of MARK cannot play video."; return false; }
bool VideoReader::frameAt(double, int, int, VideoFrame&) { return false; }

#endif

} // namespace mark
