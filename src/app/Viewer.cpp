#include "Viewer.h"
#include "Lang.h"
#include "Panels.h"
#include <cmath>
#include <map>

namespace mark {

// ---- colour presets of the spectrogram ----
juce::StringArray Viewer::colormapNames() { return { N("X-ray"), N("Classic"), N("Thermal"), N("Phosphor"), N("Viridis") }; }   // shown with T()

static juce::Colour mapColour(int map, float v) {   // v 0..1
    struct Stop { float p; juce::uint32 c; };
    static const std::vector<std::vector<Stop>> maps = {
        { { 0.0f, 0x0e0f10 }, { 0.35f, 0x1d2a36 }, { 0.6f, 0x5d7c95 }, { 0.82f, 0xb7cfe0 }, { 1.0f, 0xffffff } },                 // X-ray
        { { 0.0f, 0x0e0f10 }, { 0.3f, 0x2b1a55 }, { 0.55f, 0x8a2a7a }, { 0.78f, 0xf06a3c }, { 0.92f, 0xffc26a }, { 1.0f, 0xfff5dc } }, // Classic
        { { 0.0f, 0x0e0f10 }, { 0.4f, 0x5a0f12 }, { 0.65f, 0xc8321e }, { 0.85f, 0xffa23a }, { 1.0f, 0xffffe0 } },                 // Thermal
        { { 0.0f, 0x0e0f10 }, { 0.4f, 0x0d3320 }, { 0.7f, 0x2fa864 }, { 0.9f, 0x8fe3b0 }, { 1.0f, 0xeafff2 } },                   // Phosphor
        { { 0.0f, 0x0e0f10 }, { 0.2f, 0x440154 }, { 0.45f, 0x3b528b }, { 0.65f, 0x21918c }, { 0.85f, 0x5ec962 }, { 1.0f, 0xfde725 } } // Viridis
    };
    const auto& m = maps[(size_t)juce::jlimit(0, (int)maps.size() - 1, map)];
    v = juce::jlimit(0.0f, 1.0f, v);
    for (size_t i = 1; i < m.size(); ++i)
        if (v <= m[i].p) {
            const float t = (v - m[i - 1].p) / std::max(1e-6f, m[i].p - m[i - 1].p);
            return juce::Colour(0xff000000u | m[i - 1].c).interpolatedWith(juce::Colour(0xff000000u | m[i].c), t);
        }
    return juce::Colour(0xff000000u | m.back().c);
}

void Viewer::setItem(Item* it) {
    if (it != item) { detailSpec.reset(); detailImg = {}; detailFor = nullptr; pendingFor = nullptr; }
    // a new file, or the length became known (the analysis finished): show the whole file
    const double d = it && it->state == Item::State::Ready ? it->report.durationSec : -1.0;
    if (it != item || d != knownDuration) { item = it; knownDuration = d; showAll(); if (it != item) selId = -1; }
    repaint();
}

void Viewer::setTarget(double lufs) { target = lufs; repaint(); }

void Viewer::setColormap(int i) { cmap = (i % 5 + 5) % 5; repaint(); }

double Viewer::duration() const { return item ? std::max(0.001, item->report.durationSec) : 10.0; }

void Viewer::showAll() { v0 = 0.0; vlen = duration(); clampView(); repaint(); }

void Viewer::clampView() {
    const double d = duration();
    vlen = juce::jlimit(std::min(d, 0.05), std::max(d, 0.05), vlen);
    v0 = juce::jlimit(0.0, std::max(0.0, d - vlen), v0);
}

void Viewer::setPlayhead(double sec, bool follow) {
    play = sec;
    if (follow && (sec < v0 || sec > v0 + vlen)) { v0 = sec - vlen * 0.05; clampView(); }
    repaint();
}

void Viewer::zoomTime(double factor) {
    const double anchor = (play >= v0 && play <= v0 + vlen) ? play : v0 + vlen * 0.5;
    const double rel = (anchor - v0) / vlen;
    vlen /= factor;
    clampView();
    v0 = anchor - rel * vlen;
    clampView();
    repaint();
}
void Viewer::zoomHeight(double factor) { heightZoom = juce::jlimit(0.5, 16.0, heightZoom * factor); repaint(); }

// ---------------------------------------------------------------------------------------------------------------------
Viewer::Layout Viewer::layout() const {
    Layout l;
    l.panel = getLocalBounds().toFloat();
    auto in = l.panel.reduced(12.0f, 0.0f);
    in.removeFromTop(42.0f);     // corner texts, top
    in.removeFromBottom(28.0f);  // corner texts, bottom
    l.gutter = in.removeFromLeft(44.0f);
    l.inner = in;
    l.ruler = in.removeFromTop(20.0f);
    l.lane = in.removeFromTop(44.0f);
    in.removeFromTop(2.0f);
    if (mode == Mode::Xray) {
        l.loud = in.removeFromBottom(46.0f); in.removeFromBottom(6.0f);
        // 5.1 needs more room for its six lanes
        const int nch = item && item->peaks ? (int)item->peaks->mn.size() : 2;
        // the split between spectrum and waveform: dragged by Bernd (waveShare), else by the channel count
        const float h = in.getHeight() - 6.0f;
        const float waveH = waveShare > 0 ? juce::jlimit(36.0f, h - 60.0f, h * waveShare)
                                          : (nch > 2 ? std::min(150.0f, in.getHeight() * 0.42f) : std::min(70.0f, in.getHeight() * 0.3f));
        l.wave = in.removeFromBottom(waveH); in.removeFromBottom(6.0f);
        l.spec = in;
    } else {
        l.loud = in.removeFromBottom(58.0f); in.removeFromBottom(6.0f);
        l.wave = in;
    }
    return l;
}

float Viewer::xOf(double t, const juce::Rectangle<float>& a) const { return a.getX() + (float)((t - v0) / vlen) * a.getWidth(); }
double Viewer::tOf(float x, const juce::Rectangle<float>& a) const { return v0 + (double)((x - a.getX()) / a.getWidth()) * vlen; }

std::vector<Viewer::Placed> Viewer::placeMarkers(const juce::Rectangle<float>& lane) const {
    std::vector<Placed> out;
    if (!item) return out;
    float last[2] = { -1e9f, -1e9f };
    for (const auto& m : item->markers) {
        if (!(markerKind(m) & markerFilter)) continue;   // filtered out in the marker list
        const float x = xOf(m.time, lane);
        if (x < lane.getX() - 8 || x > lane.getRight() + 8) continue;
        // the row with the most room behind the previous marker (its text can be longer there)
        int row = -1;
        for (int r = 0; r < 2; ++r) if (x - last[r] >= 24.0f && (row < 0 || last[r] < last[row])) row = r;
        if (row >= 0) last[row] = x;
        out.push_back({ m.id, x, row });   // row -1: no room for its number, a tick shows it
    }
    return out;
}

int Viewer::markerAt(juce::Point<float> p) const {
    const auto l = layout();
    if (!l.lane.expanded(0, 2).contains(p)) return -1;
    for (const auto& pm : placeMarkers(l.lane)) {
        if (pm.row < 0) continue;
        const float cy = l.lane.getY() + 11.0f + (float)pm.row * 22.0f;
        if (p.getDistanceFrom({ pm.x, cy }) <= 11.0f) return pm.id;
    }
    return -1;
}

// ---------------------------------------------------------------------------------------------------------------------
void Viewer::drawRuler(juce::Graphics& g, juce::Rectangle<float> r) const {
    const auto& p = pal();
    static const double steps[] = { 0.04, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600 };
    const double pxPerSec = r.getWidth() / vlen;
    double step = steps[15];
    for (double s : steps) if (s * pxPerSec >= 112.0) { step = s; break; }
    g.setFont(monoFont(11.0f, false));
    // ticks on round timecode values (the file can start at any BWF timecode)
    const double off = item ? item->tcStart : 0.0;
    const double first = std::ceil((v0 + off) / step - 1e-9) * step - off;
    for (double t = first; t <= v0 + vlen + 1e-9; t += step) {
        const float x = xOf(t, r);
        g.setColour(p.viewerLine.brighter(0.3f));
        g.fillRect(x, r.getBottom() - 4.0f, 1.0f, 4.0f);
        const juce::String s(formatTimecode(t + (item ? item->tcStart : 0.0), fps));
        if (x + 92.0f <= r.getRight() + 0.5f) { g.setColour(p.viewerText); g.drawText(s, juce::Rectangle<float>(x + 3.0f, r.getY(), 92.0f, r.getHeight() - 3.0f), juce::Justification::centredLeft, false); }
    }
}

void Viewer::drawWave(juce::Graphics& g, juce::Rectangle<float> r, float gx) const {
    const auto& p = pal();
    g.setColour(p.viewerLine);
    g.drawRect(r, 1.0f);
    if (!item || !item->peaks) return;
    const Peaks& pk = *item->peaks;
    const Audio* au = item->audio.get();
    const int nc = (int)pk.mn.size();
    if (nc == 0) return;
    const double sr = item->report.sampleRate;
    const float laneH = r.getHeight() / (float)nc;
    for (int c = 0; c < nc; ++c) {
        const auto lane = juce::Rectangle<float>(r.getX(), r.getY() + laneH * (float)c, r.getWidth(), laneH).reduced(0.0f, 2.0f);
        const float mid = lane.getCentreY(), half = lane.getHeight() * 0.5f;
        g.setColour(p.viewerLine);
        g.fillRect(lane.getX(), mid, lane.getWidth(), 1.0f);
        if (c > 0) { g.setColour(p.viewerLine); g.fillRect(lane.getX(), lane.getY() - 2.0f, lane.getWidth(), 1.0f); }
        g.setColour(p.wave);
        const int w = (int)lane.getWidth();
        const double spp = vlen * sr / std::max(1, w);   // samples per pixel
        for (int x = 0; x < w; ++x) {
            const double t0 = v0 + vlen * x / w, t1 = v0 + vlen * (x + 1) / w;
            const juce::int64 s0 = (juce::int64)(t0 * sr), s1 = std::max(s0 + 1, (juce::int64)(t1 * sr));
            float lo = 0, hi = 0;
            if (spp < pk.bucket && au && c < au->channels()) {
                const auto& ch = au->ch[(size_t)c];
                for (juce::int64 i = std::max<juce::int64>(0, s0); i < std::min<juce::int64>((juce::int64)ch.size(), s1); ++i) { lo = std::min(lo, ch[(size_t)i]); hi = std::max(hi, ch[(size_t)i]); }
            } else {
                const juce::int64 b0 = s0 / pk.bucket, b1 = std::max(b0 + 1, s1 / pk.bucket);
                const auto& mn = pk.mn[(size_t)c]; const auto& mx = pk.mx[(size_t)c];
                for (juce::int64 b = std::max<juce::int64>(0, b0); b < std::min<juce::int64>((juce::int64)mn.size(), b1); ++b) { lo = std::min(lo, mn[(size_t)b]); hi = std::max(hi, mx[(size_t)b]); }
            }
            const float z = (float)heightZoom;
            const float y0 = mid - juce::jlimit(-1.0f, 1.0f, hi * z) * half, y1 = mid - juce::jlimit(-1.0f, 1.0f, lo * z) * half;
            g.fillRect(lane.getX() + (float)x, y0, 1.0f, std::max(1.0f, y1 - y0));
        }
        if (nc > 1) {
            static const char* names6[] = { "L", "R", "C", "LFE", "Ls", "Rs" };   // i18n: no
            static const char* names8[] = { "L", "R", "C", "LFE", "Lss", "Rss", "Lrs", "Rrs" };   // 7.1: side, then rear surrounds   // i18n: no
            const juce::String nm = nc == 2 ? juce::String(c == 0 ? "L" : "R") : nc == 6 ? juce::String(names6[c]) : nc == 8 ? juce::String(names8[c]) : juce::String(c + 1);
            g.setFont(monoFont(10.5f, false)); g.setColour(p.viewerText);
            g.drawText(nm, juce::Rectangle<float>(gx, mid - 6.0f, lane.getX() - gx - 6.0f, 12.0f), juce::Justification::centredRight, false);
        }
    }
}

void Viewer::drawLoudness(juce::Graphics& g, juce::Rectangle<float> r, float gx) const {
    const auto& p = pal();
    g.setColour(p.viewerLine);
    g.drawRect(r, 1.0f);
    if (!item || item->state != Item::State::Ready) return;
    double tgt = target;   // the curve's scale: target +15 / -21 LU
    if (item->report.integratedLufs > -900 && std::fabs(item->report.integratedLufs - tgt) > 15) tgt = std::round(item->report.integratedLufs);
    const double top = tgt + 15.0, bot = tgt - 21.0;
    auto yOf = [&](double l) { return r.getY() + 2.0f + (float)((top - l) / (top - bot)) * (r.getHeight() - 4.0f); };
    // target line (dashed)
    {
        const float y = yOf(tgt);
        const float dash[] = { 4.0f, 3.0f };
        g.setColour(juce::Colour(0xff7fb58a));
        g.drawDashedLine(juce::Line<float>(r.getX(), y, r.getRight(), y), dash, 2, 1.0f);
    }
    const auto& st = item->report.shortTerm;
    if (!st.empty()) {
        juce::Path path;
        bool started = false;
        const int w = (int)r.getWidth();
        for (int x = 0; x < w; x += 1) {
            const double t = v0 + vlen * x / w;
            const long k = (long)std::floor((t - 3.0) / 0.1);   // the window that ends at t
            if (k < 0 || k >= (long)st.size()) { started = false; continue; }
            const float y = juce::jlimit(r.getY() + 1.0f, r.getBottom() - 1.0f, yOf(std::max<double>(st[(size_t)k], bot - 5)));
            if (!started) { path.startNewSubPath(r.getX() + (float)x, y); started = true; }
            else path.lineTo(r.getX() + (float)x, y);
        }
        g.setColour(p.mint);
        g.strokePath(path, juce::PathStrokeType(1.3f));
    }
    // scale in the gutter: "LUFS" at the top, the target at its line
    g.setFont(monoFont(10.5f, false));
    g.setColour(p.viewerText);
    const float ty = yOf(tgt);
    if (ty - r.getY() > 24.0f) g.drawText("LUFS", juce::Rectangle<float>(gx, r.getY() + 1.0f, r.getX() - gx - 6.0f, 12.0f), juce::Justification::centredRight, false);
    g.drawText(juce::String((int)std::lround(tgt)), juce::Rectangle<float>(gx, ty - 6.0f, r.getX() - gx - 6.0f, 12.0f), juce::Justification::centredRight, false);
}

// ---------------------------------------------------------------------------------------------------------------------
// The sharp view: when the overview has fewer columns than the screen shows, the visible range (plus a margin to
// scroll into) is analysed again at screen resolution in the background. Only the newest request is worked on.
struct Viewer::Detail : juce::Thread {
    Detail() : juce::Thread("MARK spectrogram")   /* i18n: no */ { startThread(juce::Thread::Priority::low); }
    ~Detail() override { generation++; signalThreadShouldExit(); notify(); stopThread(4000); }
    void request(std::shared_ptr<const Audio> a, int64_t s0, int64_t s1, int cols, std::function<void(std::shared_ptr<const Spectro>)> done) {
        const juce::ScopedLock sl(lock);
        audio = std::move(a); r0 = s0; r1 = s1; nCols = cols; callback = std::move(done);
        ++generation;
        notify();
    }
    void run() override {
        while (!threadShouldExit()) {
            wait(-1);
            if (threadShouldExit()) return;
            std::shared_ptr<const Audio> a; int64_t s0, s1; int cols, gen;
            std::function<void(std::shared_ptr<const Spectro>)> cb;
            { const juce::ScopedLock sl(lock); a = audio; s0 = r0; s1 = r1; cols = nCols; gen = generation; cb = callback; }
            if (!a) continue;
            auto sp = computeSpectro(*a, s0, s1, cols, 512, &generation, gen);
            if (sp && generation.load() == gen && cb) cb(sp);
        }
    }
    juce::CriticalSection lock;
    std::shared_ptr<const Audio> audio;
    int64_t r0 = 0, r1 = 0; int nCols = 0;
    std::function<void(std::shared_ptr<const Spectro>)> callback;
    std::atomic<int> generation { 0 };
};

Viewer::Viewer() : detail(std::make_unique<Detail>()) {}
Viewer::~Viewer() { detail.reset(); }

const juce::Image& Viewer::imageFor(SpecImage& si, const std::shared_ptr<const Spectro>& s) {
    if (si.src != s || si.map != cmap || !si.img.isValid()) {
        si.src = s; si.map = cmap;
        si.img = juce::Image(juce::Image::RGB, s->cols, s->rows, false);
        juce::PixelARGB lut[256];
        for (int i = 0; i < 256; ++i) {
            // -120..0 dB, shown from -100 dB, a slight curve for the quiet part
            const float db = -120.0f + 120.0f * (float)i / 255.0f;
            lut[i] = mapColour(cmap, std::pow(juce::jlimit(0.0f, 1.0f, (db + 100.0f) / 100.0f), 1.25f)).getPixelARGB();
        }
        juce::Image::BitmapData bd(si.img, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < s->rows; ++y) {
            const int row = s->rows - 1 - y;
            for (int c = 0; c < s->cols; ++c) {
                const auto px = lut[s->v[(size_t)c * (size_t)s->rows + (size_t)row]];
                bd.setPixelColour(c, y, juce::Colour(px));
            }
        }
    }
    return si.img;
}

void Viewer::drawSpecImage(juce::Graphics& g, juce::Rectangle<float> r, const juce::Image& img, const Spectro& s) const {
    // column c covers [startSec + c * spc, startSec + (c + 1) * spc]: placed with sub-pixel accuracy
    const double pxPerSec = r.getWidth() / vlen;
    const float x0 = r.getX() + (float)((s.startSec - v0) * pxPerSec);
    const float sx = (float)(s.secondsPerCol * pxPerSec), sy = r.getHeight() / (float)s.rows;
    juce::Graphics::ScopedSaveState st(g);
    g.reduceClipRegion(r.toNearestInt());
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.drawImageTransformed(img, juce::AffineTransform::scale(sx, sy).translated(x0, r.getY()));
}

void Viewer::requestDetail(juce::Rectangle<float> r) {
    if (!item || !item->audio || !item->spectro) return;
    const Spectro& ov = *item->spectro;
    const double wantSpc = vlen / (r.getWidth() * 2.0);   // two columns per point: sharp on Retina screens
    if (ov.secondsPerCol <= wantSpc * 1.01) { detailSpec.reset(); return; }   // the overview is sharp enough
    // is the last sharp view still good? (covers the view and is fine enough)
    if (detailSpec && detailFor == item) {
        const double a = detailSpec->startSec, b = a + detailSpec->cols * detailSpec->secondsPerCol;
        const bool covers = a <= v0 + 1e-6 && b >= std::min(v0 + vlen, item->report.durationSec) - 1e-6;
        const bool fine = detailSpec->secondsPerCol <= wantSpc * 1.6 && detailSpec->secondsPerCol >= wantSpc * 0.4;
        if (covers && fine) return;
    }
    // the visible range and half a screen on each side (scrolling stays sharp)
    const double fs = item->report.sampleRate;
    const double t0 = std::max(0.0, v0 - vlen * 0.5), t1 = std::min(item->report.durationSec, v0 + vlen * 1.5);
    const int cols = juce::jlimit(16, 12000, (int)std::lround((t1 - t0) / wantSpc));
    if (pendingT0 == t0 && pendingT1 == t1 && pendingFor == item) return;
    pendingT0 = t0; pendingT1 = t1; pendingFor = item;
    juce::Component::SafePointer<Viewer> self(this);
    const Item* forItem = item;
    detail->request(item->audio, (int64_t)(t0 * fs), (int64_t)(t1 * fs), cols, [self, forItem](std::shared_ptr<const Spectro> sp) {
        juce::MessageManager::callAsync([self, forItem, sp] {
            if (self == nullptr || self->item != forItem) return;
            self->detailSpec = sp; self->detailFor = forItem;
            self->pendingFor = nullptr;
            self->repaint();
        });
    });
}

void Viewer::drawSpectro(juce::Graphics& g, juce::Rectangle<float> r, float gx) {
    const auto& p = pal();
    if (!item || !item->spectro || item->spectro->cols == 0) {
        g.setColour(p.viewerLine); g.drawRect(r, 1.0f);
        // no text here: while a file is analysed the panel shows one line with the file name and a moving bar
        return;
    }
    if (detailFor != item) { detailSpec.reset(); detailImg = {}; }
    // the overview first, the sharp view over it where it has data
    drawSpecImage(g, r, imageFor(overviewImg, item->spectro), *item->spectro);
    requestDetail(r);
    if (detailSpec && detailFor == item) {
        const double a = detailSpec->startSec, b = a + detailSpec->cols * detailSpec->secondsPerCol;
        if (b > v0 && a < v0 + vlen) drawSpecImage(g, r, imageFor(detailImg, detailSpec), *detailSpec);
    }
    // frequency scale, in the gutter
    g.setFont(monoFont(10.5f, false));
    const double fHi = std::min(20000.0, item->report.sampleRate * 0.5);
    for (double f : { 100.0, 1000.0, 10000.0 }) {
        const float rel = (float)(std::log(f / 30.0) / std::log(fHi / 30.0));
        const float y = r.getBottom() - rel * r.getHeight();
        if (y < r.getY() + 8 || y > r.getBottom() - 8) continue;
        g.setColour(p.viewerText); g.fillRect(r.getX() - 4.0f, y, 3.0f, 1.0f);
        g.drawText(f >= 1000 ? juce::String((int)(f / 1000)) + "k" : juce::String((int)f), juce::Rectangle<float>(gx, y - 6.0f, r.getX() - gx - 6.0f, 12.0f), juce::Justification::centredRight, false);
    }
}

void Viewer::paint(juce::Graphics& g) {
    const auto& p = pal();
    const auto l = layout();
    g.setColour(p.viewer);
    g.fillRoundedRectangle(l.panel, 10.0f);
    g.setColour(p.ln);
    g.drawRoundedRectangle(l.panel.reduced(0.5f), 10.0f, 1.0f);

    // ---- corner texts (own bands: nothing is drawn under them) ----
    g.setFont(monoFont(12.0f, false));
    g.setColour(p.mint);
    const auto top = juce::Rectangle<float>(l.panel.getX() + 12.0f, l.panel.getY() + 6.0f, l.panel.getWidth() - 24.0f, 34.0f);
    const auto bottom = juce::Rectangle<float>(l.panel.getX() + 12.0f, l.panel.getBottom() - 24.0f, l.panel.getWidth() - 24.0f, 18.0f);
    const float halfW = top.getWidth() * 0.5f - 6.0f;
    if (item) {
        const auto& rp = item->report;
        const auto left = top.withWidth(halfW);
        g.drawText(item->file.getFileName(), left.withHeight(17.0f), juce::Justification::topLeft, true);
        // the verdict in its own colour: red for a fail, orange with notes, green only for a pass
        const auto line2r = left.withTrimmedTop(17.0f).withHeight(17.0f);
        if (item->state == Item::State::Ready) {
            const Verdict v = item->qc();
            g.setColour(v == Verdict::NeedsCorrection ? p.fail : v == Verdict::ApprovedWithNotes ? p.warn : p.pass);
            g.drawText(verdictLabel(v, studio), line2r, juce::Justification::topLeft, true);
        } else {
            g.setColour(p.viewerText);
            g.drawText(T(item->state == Item::State::Failed ? "Cannot read the file" : "Analysing ..."), line2r, juce::Justification::topLeft, true);
        }
        g.setColour(p.mint);
        // right corner: two single lines, each cut with "..." when narrow (never wrapped into the ruler)
        juce::String fmt = item->format, line2 = juce::String(fps, 0) + " fps · "_u + juce::String(formatTimecode(rp.durationSec, fps));   // i18n: no
        if (rp.dolbyE.decoded) {
            // the carrier on the first line, the decoded programme on the second
            const auto& d = rp.dolbyE;
            fmt = fmt.upToFirstOccurrenceOf(" · Dolby E"_u, false, false) + " · Dolby E "_u + juce::String(d.config);   // i18n: no
            const juce::String prog = d.programme < (int)d.programmes.size() ? juce::String(d.programmes[(size_t)d.programme]) : juce::String();
            line2 = TF("programme {1} ({2})", d.programme + 1, prog) + " · "_u + line2;
        } else if (rp.channels > 0)
            fmt << " · "_u << (rp.channels == 1 ? T("mono") : rp.channels == 2 ? T("stereo") : rp.channels == 6 ? juce::String("5.1") : rp.channels == 8 ? juce::String("7.1") : TF("{1} ch", rp.channels));
        const auto right = top.withTrimmedLeft(halfW + 12.0f);
        g.drawText(fmt, right.withHeight(17.0f), juce::Justification::topRight, true);
        g.drawText(line2, right.withTrimmedTop(17.0f).withHeight(17.0f), juce::Justification::topRight, true);
        const double zoom = duration() / vlen;
        g.drawText("TC " + juce::String(formatTimecode(item->tcStart + play, fps)) + " · "_u + TF("zoom {1}", zoom < 1.05 ? juce::String("1:1") : juce::String(zoom, 1) + "x"),   // i18n: no
                   bottom.withWidth(halfW), juce::Justification::centredLeft, false);
        if (item->state == Item::State::Ready) {
            // only the values of active parameters
            auto on = [this](const char* id) { return std::find(inactive.begin(), inactive.end(), std::string(id)) == inactive.end(); };
            juce::StringArray parts;
            if (on("lufs")) parts.add(juce::String(rp.integratedLufs > -900 ? rp.integratedLufs : -99.0, 1) + " LUFS");   // i18n: no
            if (on("lra")) parts.add("LRA " + juce::String(rp.loudnessRangeLu, 1));   // i18n: no
            if (on("tp")) parts.add("TP " + juce::String(rp.truePeakDbtp > -900 ? rp.truePeakDbtp : -99.0, 1));   // i18n: no
            g.drawText(parts.joinIntoString(" · "_u), bottom.withTrimmedLeft(halfW + 12.0f), juce::Justification::centredRight, false);
        }
    } else {
        g.drawText(T("No file"), top.withHeight(14.0f), juce::Justification::topLeft, false);
    }

    drawRuler(g, l.ruler);
    if (mode == Mode::Xray) drawSpectro(g, l.spec, l.gutter.getX());
    drawWave(g, l.wave, l.gutter.getX());
    drawLoudness(g, l.loud, l.gutter.getX());

    if (item) {
        // ---- markers: a thin line through the content and a numbered flag in the lane ----
        const auto content = juce::Rectangle<float>(l.inner.getX(), l.lane.getBottom(), l.inner.getWidth(), l.loud.getBottom() - l.lane.getBottom());
        g.saveState();
        g.reduceClipRegion(content.toNearestInt());
        for (const auto& m : item->markers) {
            if (!(markerKind(m) & markerFilter)) continue;
            const juce::Colour c = m.ignored ? p.viewerText.withAlpha(0.28f) : (m.status == Status::Fail ? p.failMark : m.status == Status::Info && m.automatic ? p.info : p.coral);
            const float x = xOf(m.time, content);
            if (m.end > m.time) {
                const float x1 = xOf(m.end, content);
                g.setColour(c.withAlpha(m.id == selId ? 0.18f : 0.10f));
                g.fillRect(juce::Rectangle<float>(x, content.getY(), std::max(1.0f, x1 - x), content.getHeight()));
            }
            g.setColour(c.withAlpha(m.id == selId ? 0.9f : 0.45f));
            g.fillRect(x, content.getY(), 1.0f, content.getHeight());
        }
        g.restoreState();
        int number = 0;
        std::map<int, int> numbers;
        for (const auto& m : item->markers) numbers[m.id] = ++number;
        const auto placed = placeMarkers(l.lane);
        for (size_t k = 0; k < placed.size(); ++k) {
            const auto& pm = placed[k];
            const Marker* m = nullptr;
            for (const auto& mm : item->markers) if (mm.id == pm.id) m = &mm;
            if (!m) continue;
            const juce::Colour c = m->ignored ? p.viewerText.withAlpha(0.3f) : (m->status == Status::Fail ? p.failMark : m->status == Status::Info && m->automatic ? p.info : p.coral);
            if (pm.row < 0) { g.setColour(c); g.fillRect(pm.x - 0.5f, l.lane.getBottom() - 5.0f, 1.0f, 5.0f); continue; }
            const float cy = l.lane.getY() + 11.0f + (float)pm.row * 22.0f;
            const auto circle = juce::Rectangle<float>(19.0f, 19.0f).withCentre({ pm.x, cy });
            // own markers: a rounded square (the shape tells them apart, not only the colour); automatic ones: a circle
            if (!m->automatic) {
                if (m->id == selId) { g.setColour(c); g.fillRoundedRectangle(circle, 4.0f); g.setColour(p.viewer); }
                else { g.setColour(p.viewer); g.fillRoundedRectangle(circle, 4.0f); g.setColour(c); g.drawRoundedRectangle(circle.reduced(0.75f), 4.0f, 1.8f); }
            } else if (m->id == selId) { g.setColour(c); g.fillEllipse(circle); g.setColour(p.viewer); }
            else { g.setColour(p.viewer); g.fillEllipse(circle); g.setColour(c); g.drawEllipse(circle.reduced(0.75f), 1.5f); }
            g.setFont(monoFont(10.0f, true));
            g.drawText(juce::String(numbers[m->id]), circle, juce::Justification::centred, false);
            // the first words of the note, up to the next marker in the same row (cut with "...", never on top of it)
            float limit = l.lane.getRight();
            for (size_t j = k + 1; j < placed.size(); ++j) if (placed[j].row == pm.row) { limit = placed[j].x - 13.0f; break; }
            const auto textArea = juce::Rectangle<float>(circle.getRight() + 5.0f, cy - 9.0f, std::min(220.0f, limit - circle.getRight() - 11.0f), 18.0f);
            if (textArea.getWidth() >= 34.0f) {
                g.setFont(uiFont(10.5f));
                g.setColour(m->ignored ? p.viewerText.withAlpha(0.3f) : c.interpolatedWith(juce::Colours::white, 0.25f));
                g.drawText(juce::String::fromUTF8(m->text.c_str()), textArea, juce::Justification::centredLeft, true);
            }
        }
        // ---- playhead ----
        const float px = xOf(play, l.ruler);
        if (px >= l.inner.getX() - 0.5f && px <= l.inner.getRight() + 0.5f) {
            // through the ruler and the content, not through the marker lane (its texts stay readable)
            g.setColour(p.mint);
            g.fillRect(px - 0.5f, l.ruler.getY(), 1.0f, l.ruler.getHeight());
            g.fillRect(px - 0.5f, l.lane.getBottom(), 1.0f, l.loud.getBottom() - l.lane.getBottom());
            juce::Path tri; tri.addTriangle(px - 4.0f, l.ruler.getY(), px + 4.0f, l.ruler.getY(), px, l.ruler.getY() + 5.0f);
            g.fillPath(tri);
        }
    }
    // ---- X-ray: a small grip between spectrum and waveform (drag to share the height) ----
    if (mode == Mode::Xray && item && item->state == Item::State::Ready) {
        const float y = (l.spec.getBottom() + l.wave.getY()) * 0.5f, cx = l.inner.getRight() - 24.0f;
        g.setColour(p.viewerText.withAlpha(0.7f));
        for (int k = -1; k <= 1; ++k) g.fillRoundedRectangle(cx + k * 6.0f - 1.5f, y - 1.0f, 3.0f, 2.0f, 1.0f);
    }
    // ---- still analysing: say so, with a moving bar (the analysis has no percentage; it is a few seconds per file) ----
    if (item && (item->state == Item::State::Analysing || item->state == Item::State::Queued)) {
        const auto c = l.panel.getCentre();
        g.setFont(uiFont(14.0f, true)); g.setColour(p.viewerText);
        g.drawText(TF("Analysing {1} ...", item->file.getFileName()), juce::Rectangle<float>(l.panel.getWidth() - 40.0f, 22.0f).withCentre({ c.x, c.y - 18.0f }),
                   juce::Justification::centred, true);
        auto bar = juce::Rectangle<float>(std::min(320.0f, l.panel.getWidth() - 80.0f), 6.0f).withCentre({ c.x, c.y + 10.0f });
        g.setColour(p.viewerLine); g.fillRoundedRectangle(bar, 3.0f);
        const float ph = (float)(juce::Time::getMillisecondCounter() % 1400) / 1400.0f;
        const float w = bar.getWidth() * 0.3f, x = bar.getX() + (bar.getWidth() + w) * ph - w;
        g.setColour(p.accent);
        g.fillRoundedRectangle(juce::Rectangle<float>(x, bar.getY(), w, bar.getHeight()).getIntersection(bar), 3.0f);
        if (!isTimerRunning()) startTimerHz(30);
    } else if (isTimerRunning()) stopTimer();
}

// ---------------------------------------------------------------------------------------------------------------------
// X-ray: the 6 px between spectrum and waveform is a handle (drag: their heights; double-click: back to normal)
bool Viewer::onSplit(juce::Point<float> p) const {
    if (mode != Mode::Xray || !item) return false;
    const auto l = layout();
    return p.x >= l.inner.getX() && p.x <= l.inner.getRight() && p.y >= l.spec.getBottom() - 2.0f && p.y <= l.wave.getY() + 2.0f;
}

void Viewer::mouseDown(const juce::MouseEvent& e) {
    if (!item) return;
    if (onSplit(e.position)) { splitting = true; return; }
    const int id = markerAt(e.position);
    if (id >= 0 && e.mods.isAltDown()) { if (onDeleteMarker) onDeleteMarker(id); return; }   // Alt+click: away with it
    if (id >= 0) {
        selId = id;
        if (onSelectMarker) onSelectMarker(id);
        for (const auto& m : item->markers) if (m.id == id && !m.automatic) dragId = id;
        repaint();
        return;
    }
    const auto l = layout();
    if (e.position.y >= l.ruler.getY() && e.position.y <= l.loud.getBottom()) {
        scrubbing = true;
        if (onSeek) onSeek(juce::jlimit(0.0, duration(), tOf(e.position.x, l.inner)));
    }
}

void Viewer::mouseDrag(const juce::MouseEvent& e) {
    const auto l = layout();
    if (splitting) {
        const float top = l.spec.getY(), bottom = l.wave.getBottom();
        waveShare = juce::jlimit(0.08f, 0.9f, (bottom - e.position.y) / std::max(1.0f, bottom - top - 6.0f));
        repaint();
        return;
    }
    const double t = juce::jlimit(0.0, duration(), tOf(e.position.x, l.inner));
    if (dragId >= 0 && e.getDistanceFromDragStart() > 3) { if (onMoveMarker) onMoveMarker(dragId, t); return; }
    if (scrubbing && onSeek) onSeek(t);
}

void Viewer::mouseUp(const juce::MouseEvent&) {
    if (splitting && onSplitChanged) onSplitChanged(waveShare);
    dragId = -1; scrubbing = false; splitting = false;
}

void Viewer::mouseDoubleClick(const juce::MouseEvent& e) {
    if (onSplit(e.position)) { waveShare = -1.0f; if (onSplitChanged) onSplitChanged(waveShare); repaint(); return; }
    const int id = markerAt(e.position);
    if (id >= 0 && onEditMarker) onEditMarker(id);
}

void Viewer::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (e.mods.isCommandDown() || e.mods.isCtrlDown()) {
        // zoom around the mouse
        const auto l = layout();
        const double anchor = tOf(e.position.x, l.inner), rel = (anchor - v0) / vlen;
        vlen /= std::pow(1.6, (double)w.deltaY * 4.0);
        clampView(); v0 = anchor - rel * vlen; clampView();
    } else {
        const float d = std::fabs(w.deltaX) > std::fabs(w.deltaY) ? -w.deltaX : -w.deltaY;
        v0 += (double)d * vlen * 0.5;
        clampView();
    }
    repaint();
}

void Viewer::mouseMove(const juce::MouseEvent& e) {
    setMouseCursor(onSplit(e.position) ? juce::MouseCursor::UpDownResizeCursor
                   : markerAt(e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

} // namespace mark
