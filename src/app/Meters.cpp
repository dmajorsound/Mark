#include "Lang.h"
#include "Meters.h"
#include "Theme.h"
#include <cmath>

namespace mark {

static constexpr float kFloor = -60.0f;   // the bottom of the scale

int Meters::preferredWidth(int forHeight) const {
    const int bars = 34 + channels * 14 + (channels - 1) * 3 + 8;
    // the scope only where it fits under the bars (see scopeArea); before the first layout: assume it does
    const bool scope = showScope && (channels == 2 || channels == 6) && ((forHeight < 0 ? getHeight() : forHeight) <= 0 || (forHeight < 0 ? getHeight() : forHeight) - 230 - 30 >= 90);
    return scope ? std::max(bars, 176) : bars;   // the scope wants a square of ~160 px
}

// the scope: a square at the bottom (above the channel names stay the bars)
juce::Rectangle<float> Meters::scopeArea() const {
    if (!showScope || (channels != 2 && channels != 6)) return {};
    auto r = getLocalBounds().toFloat().reduced(8.0f, 0.0f);
    // the bars keep at least 230 px; a smaller scope down to 90 px, else none (a low window)
    const float below = channels == 2 ? 30.0f : 10.0f;
    const float side = std::min(r.getWidth(), r.getHeight() - 230.0f - below);
    if (side < 90.0f) return {};
    return r.removeFromBottom(side + below).withTrimmedBottom(below).withSizeKeepingCentre(side, side);
}

void Meters::mouseDown(const juce::MouseEvent& e) {
    const auto sa = scopeArea();
    if (!sa.isEmpty() && e.position.y >= sa.getY() - 4.0f) { setScopeShown(false); if (onScopeToggled) onScopeToggled(false); return; }
    if (!showScope && (channels == 2 || channels == 6) && e.position.y > getHeight() - 40.0f) { setScopeShown(true); if (onScopeToggled) onScopeToggled(true); return; }
    std::fill(clip.begin(), clip.end(), false); maxPeak = -120.0f; repaint();
}
void Meters::mouseMove(const juce::MouseEvent& e) {
    const auto sa = scopeArea();
    const char* h = N("Peak meters · sample peak per channel, the highest as a number. Click: reset the clip lights");
    if (!sa.isEmpty() && e.position.y >= sa.getY() - 4.0f)
        h = channels == 2 ? N("Goniometer · mid up, side across: a vertical line is mono, a wide round cloud is wide stereo, a horizontal line is out of phase. Below: the correlation. Click: hide")
                          : N("Surround analyzer · each channel's level at its ITU speaker position (L 30, C 0, R 30, Ls / Rs 110 degrees); dots between two speakers are phantom sources. Right: LFE. Click: hide");
    else if (!showScope && (channels == 2 || channels == 6) && e.position.y > getHeight() - 40.0f) h = N("Click: show the scope again");
    getProperties().set("hint", juce::String::fromUTF8(h));
}

void Meters::update(const std::shared_ptr<const Audio>& a, double pos, bool playing) {
    if (frozen) return;
    const int nc = a ? std::max(1, a->channels()) : 2;
    if (nc != channels || (int)level.size() != nc) {
        channels = nc;
        level.assign((size_t)nc, kFloor); hold.assign((size_t)nc, kFloor); holdTime.assign((size_t)nc, 0.0); clip.assign((size_t)nc, false);
        maxPeak = -120.0f;
        if (auto* p = getParentComponent()) p->resized();   // more channels: a wider meter
    }
    const uint32_t now = juce::Time::getMillisecondCounter();
    const double dt = lastMs ? (now - lastMs) / 1000.0 : 0.0;
    lastMs = now;
    // the peaks since the last update (at most 100 ms back), when playing; else the bars fall
    std::vector<float> peak((size_t)nc, kFloor - 10.0f);
    if (a && playing && pos > 0) {
        const double from = lastPos >= 0 && lastPos < pos && pos - lastPos < 0.1 ? lastPos : pos - std::min(0.05, dt);
        const int64_t s0 = std::max<int64_t>(0, (int64_t)(from * a->sampleRate)), s1 = std::min<int64_t>(a->length(), (int64_t)(pos * a->sampleRate) + 1);
        for (int c = 0; c < nc && c < a->channels(); ++c) {
            float m = 0.0f;
            const float* x = a->ch[(size_t)c].data();
            for (int64_t i = s0; i < s1; ++i) m = std::max(m, std::abs(x[i]));
            peak[(size_t)c] = m > 0 ? 20.0f * std::log10(m) : -120.0f;
        }
    }
    // the scope: the last ~40 ms around the playhead (stereo), the last 100 ms per channel (5.1)
    if (a && playing && pos > 0 && showScope) {
        const int64_t end = std::min<int64_t>(a->length(), (int64_t)(pos * a->sampleRate));
        if (nc == 2) {
            const int64_t n = (int64_t)(0.04 * a->sampleRate), s0 = std::max<int64_t>(0, end - n);
            gonio.clear();
            double lr = 0, ll = 0, rr = 0;
            const float* L = a->ch[0].data(); const float* R = a->ch[1].data();
            for (int64_t i = s0; i < end; ++i) {
                lr += (double)L[i] * R[i]; ll += (double)L[i] * L[i]; rr += (double)R[i] * R[i];
                if ((i & 1) == 0) gonio.push_back({ (L[i] - R[i]) * 0.7071f, (L[i] + R[i]) * 0.7071f });
            }
            const float c = (ll > 1e-12 && rr > 1e-12) ? (float)(lr / std::sqrt(ll * rr)) : 0.0f;
            correlation += (c - correlation) * 0.3f;
        } else if (nc == 6) {
            const int64_t n = (int64_t)(0.1 * a->sampleRate), s0 = std::max<int64_t>(0, end - n);
            if (rms.size() != 6) rms.assign(6, kFloor);
            std::vector<double> e(6, 0.0);
            for (int c = 0; c < 6; ++c) { const float* x = a->ch[(size_t)c].data(); for (int64_t i = s0; i < end; ++i) e[(size_t)c] += (double)x[i] * x[i]; }
            for (int c = 0; c < 6; ++c) {
                const double m = end > s0 ? e[(size_t)c] / (double)(end - s0) : 0.0;
                const float db = m > 1e-12 ? (float)(10.0 * std::log10(m)) : -120.0f;
                rms[(size_t)c] = std::max(db, rms[(size_t)c] - (float)(20.0 * dt));   // rises at once, falls 20 dB / s
                rms[(size_t)c] = std::max(rms[(size_t)c], kFloor);
            }
            // how coherent neighbouring speakers are (a phantom source between them)
            static const int pairs[5][2] = { { 0, 2 }, { 2, 1 }, { 1, 5 }, { 5, 4 }, { 4, 0 } };   // L-C, C-R, R-Rs, Rs-Ls, Ls-L
            if (pairCorr.size() != 5) pairCorr.assign(5, 0.0f);
            for (int k = 0; k < 5; ++k) {
                const float* x = a->ch[(size_t)pairs[k][0]].data(); const float* y = a->ch[(size_t)pairs[k][1]].data();
                double xy = 0;
                for (int64_t i = s0; i < end; ++i) xy += (double)x[i] * y[i];
                const double d = std::sqrt(e[(size_t)pairs[k][0]] * e[(size_t)pairs[k][1]]);
                pairCorr[(size_t)k] = d > 1e-12 ? (float)(xy / d) : 0.0f;
            }
        }
    } else if (!playing) {
        for (auto& v : rms) v = std::max(kFloor, v - (float)(20.0 * dt));
    }
    lastPos = pos;
    for (int c = 0; c < nc; ++c) {
        auto& l = level[(size_t)c];
        // instant rise, fall of 24 dB per second
        l = std::max(peak[(size_t)c], l - (float)(24.0 * dt));
        l = std::max(l, kFloor);
        if (peak[(size_t)c] >= hold[(size_t)c]) { hold[(size_t)c] = peak[(size_t)c]; holdTime[(size_t)c] = now / 1000.0; }
        else if (now / 1000.0 - holdTime[(size_t)c] > 1.5) hold[(size_t)c] = std::max(kFloor, hold[(size_t)c] - (float)(12.0 * dt));
        if (peak[(size_t)c] >= -0.1f) clip[(size_t)c] = true;
        if (playing) maxPeak = std::max(maxPeak, peak[(size_t)c]);
    }
    repaint();
}

void Meters::paint(juce::Graphics& g) {
    const auto& p = pal();
    auto r = getLocalBounds().toFloat();
    g.setColour(p.viewer); g.fillRoundedRectangle(r, 10.0f);
    g.setColour(p.ln); g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
    // the scope at the bottom; the bars above it
    if (const auto sa = scopeArea(); !sa.isEmpty()) {
        r.setBottom(sa.getY() - 10.0f);
        g.setColour(p.viewerLine); g.fillRect(juce::Rectangle<float>(r.getX() + 8.0f, sa.getY() - 6.0f, r.getWidth() - 16.0f, 1.0f));
        if (channels == 2) paintGonio(g, sa); else paintSurround(g, sa);
    } else if (channels == 2 || channels == 6) {
        g.setFont(uiFont(9.5f)); g.setColour(p.viewerText.withAlpha(0.5f));
        g.drawText(T("Scope"), r.removeFromBottom(16.0f), juce::Justification::centred, false);
    }
    // the highest peak since the last reset, on top
    g.setFont(monoFont(11.0f, true));
    g.setColour(maxPeak >= -0.1f ? p.fail : p.viewerText);
    g.drawText(maxPeak <= -100.0f ? juce::String("-inf") : juce::String(maxPeak, 1), r.removeFromTop(26.0f).reduced(4.0f, 0.0f), juce::Justification::centred, false);
    r.removeFromBottom(22.0f);   // channel names
    auto area = r.reduced(6.0f, 4.0f);
    auto scale = area.removeFromLeft(26.0f);
    const float top = area.getY() + 8.0f, bottom = area.getBottom();   // 8 px for the clip lights
    auto yOf = [&](float db) { return bottom - (bottom - top) * (juce::jlimit(kFloor, 0.0f, db) - kFloor) / -kFloor; };
    g.setFont(monoFont(9.5f, false)); g.setColour(p.viewerText);
    for (float db : { 0.0f, -6.0f, -12.0f, -18.0f, -24.0f, -36.0f, -48.0f, -60.0f }) {
        const float y = yOf(db);
        g.drawText(juce::String((int)db), juce::Rectangle<float>(scale.getX() - 4.0f, y - 6.0f, scale.getWidth(), 12.0f), juce::Justification::centredRight, false);
    }
    static const char* names6[] = { "L", "R", "C", "LFE", "Ls", "Rs" };   // i18n: no
    static const char* names8[] = { "L", "R", "C", "LFE", "Lss", "Rss", "Lrs", "Rrs" };   // i18n: no
    const float bw = 14.0f, gap = 3.0f;
    for (int c = 0; c < channels && c < (int)level.size(); ++c) {
        const float x = area.getX() + 4.0f + c * (bw + gap);
        const auto bar = juce::Rectangle<float>(x, top, bw, bottom - top);
        g.setColour(p.viewerLine); g.fillRect(bar);
        // green up to -18, then yellow to -6, red above (each drawn only as far as the level reaches)
        const float y = yOf(level[(size_t)c]);
        auto fill = [&](float from, float to, juce::Colour col) {
            const float y0 = yOf(to), y1 = yOf(from);
            const float yy = std::max(y, y0);
            if (yy < y1) { g.setColour(col); g.fillRect(juce::Rectangle<float>(x, yy, bw, y1 - yy)); }
        };
        fill(kFloor, -18.0f, p.pass);
        fill(-18.0f, -6.0f, p.warn);
        fill(-6.0f, 0.0f, p.fail);
        if (hold[(size_t)c] > kFloor) { g.setColour(juce::Colours::white.withAlpha(0.85f)); g.fillRect(x, yOf(hold[(size_t)c]) - 1.0f, bw, 2.0f); }
        // clip light
        g.setColour(clip[(size_t)c] ? p.fail : p.viewerLine);
        g.fillRect(juce::Rectangle<float>(x, area.getY(), bw, 5.0f));
        const char* nm = channels == 6 ? names6[c] : channels == 8 ? names8[c] : channels == 2 ? (c == 0 ? "L" : "R") : nullptr;
        g.setFont(uiFont(channels > 2 ? 9.0f : 10.5f)); g.setColour(p.viewerText);
        g.drawText(nm ? juce::String(nm) : juce::String(c + 1), juce::Rectangle<float>(x - 4.0f, bottom + 4.0f, bw + 8.0f, 14.0f), juce::Justification::centred, false);
    }
}

void Meters::scopeForTests() {
    gonio.clear();
    juce::Random r(7);
    for (int i = 0; i < 900; ++i) {   // a wide, mostly in-phase stereo cloud
        const float m = (r.nextFloat() - 0.5f) * 0.9f, sd = (r.nextFloat() - 0.5f) * 0.45f;
        gonio.push_back({ sd, m });
    }
    correlation = 0.62f;
    rms = level;                    // the bar levels
    pairCorr = { 0.8f, 0.7f, 0.1f, 0.4f, 0.1f };
}

// stereo: mid up, side across, 45-degree lines for L and R; the correlation as a bar underneath
void Meters::paintGonio(juce::Graphics& g, juce::Rectangle<float> a) {
    const auto& p = pal();
    const auto c = a.getCentre();
    const float rad = a.getWidth() * 0.5f;
    g.setColour(p.viewerLine);
    g.drawEllipse(a.reduced(1.0f), 1.0f);
    g.drawLine(c.x, a.getY(), c.x, a.getBottom(), 1.0f);
    g.drawLine(a.getX(), c.y, a.getRight(), c.y, 1.0f);
    g.drawLine(c.x - rad * 0.707f, c.y - rad * 0.707f, c.x + rad * 0.707f, c.y + rad * 0.707f, 0.6f);
    g.drawLine(c.x + rad * 0.707f, c.y - rad * 0.707f, c.x - rad * 0.707f, c.y + rad * 0.707f, 0.6f);
    g.setFont(uiFont(9.0f)); g.setColour(p.viewerText.withAlpha(0.7f));
    g.drawText("M", juce::Rectangle<float>(c.x + 3.0f, a.getY() + 1.0f, 14.0f, 11.0f), juce::Justification::centredLeft, false);   // i18n: no
    g.drawText("L", juce::Rectangle<float>(a.getX() + 4.0f, a.getY() + 4.0f, 12.0f, 11.0f), juce::Justification::centred, false);   // i18n: no
    g.drawText("R", juce::Rectangle<float>(a.getRight() - 16.0f, a.getY() + 4.0f, 12.0f, 11.0f), juce::Justification::centred, false);   // i18n: no
    // the points, scaled so that 0 dBFS reaches the circle (quiet material: a small cloud, as on a real goniometer)
    g.setColour(p.mint.withAlpha(0.55f));
    for (const auto& pt : gonio) {
        // log-like scaling keeps quiet mixes visible: -40 dB still reaches about a third
        const float m = std::sqrt(pt.x * pt.x + pt.y * pt.y);
        if (m < 1e-6f) continue;
        const float db = 20.0f * std::log10(m), k = juce::jlimit(0.0f, 1.0f, (db + 48.0f) / 48.0f) / m;
        g.fillRect(c.x - pt.x * k * rad, c.y - pt.y * k * rad, 1.6f, 1.6f);
    }
    // correlation: -1 .. +1
    auto bar = juce::Rectangle<float>(a.getX(), a.getBottom() + 8.0f, a.getWidth(), 6.0f);
    g.setColour(p.viewerLine); g.fillRoundedRectangle(bar, 3.0f);
    const float x = bar.getCentreX() + correlation * bar.getWidth() * 0.5f;
    g.setColour(correlation < 0.0f ? p.fail : correlation < 0.3f ? p.warn : p.pass);
    g.fillRect(juce::Rectangle<float>(std::min(x, bar.getCentreX()), bar.getY(), std::abs(x - bar.getCentreX()), bar.getHeight()));
    g.setColour(p.viewerText.withAlpha(0.6f)); g.fillRect(bar.getCentreX(), bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
    g.setFont(monoFont(9.5f, false)); g.setColour(p.viewerText);
    g.drawText(juce::String(correlation, 2), juce::Rectangle<float>(a.getX(), bar.getBottom() + 1.0f, a.getWidth(), 12.0f), juce::Justification::centred, false);
}

// 5.1: the speakers at their ITU angles; level -60 .. 0 dB from the centre to the circle
void Meters::paintSurround(juce::Graphics& g, juce::Rectangle<float> a) {
    const auto& p = pal();
    const auto c = a.getCentre();
    const float rad = a.getWidth() * 0.5f - 18.0f;   // room for the speaker names
    g.setColour(p.viewerLine);
    for (float k : { 1.0f, 0.667f, 0.333f }) g.drawEllipse(juce::Rectangle<float>(rad * 2 * k, rad * 2 * k).withCentre(c), 1.0f);   // 0, -20, -40 dB
    // channel index (L R C LFE Ls Rs) -> angle (degrees, 0 = front, clockwise)
    static const int chans[5] = { 0, 2, 1, 5, 4 };                 // L C R Rs Ls: around the circle
    static const float deg[6] = { -30.0f, 30.0f, 0.0f, 0.0f, -110.0f, 110.0f };
    static const char* names[6] = { "L", "R", "C", "LFE", "Ls", "Rs" };   // i18n: no
    auto at = [&](float angle, float r01) {
        const float t = juce::degreesToRadians(angle);
        return juce::Point<float>(c.x + std::sin(t) * rad * r01, c.y - std::cos(t) * rad * r01);
    };
    auto r01 = [&](int ch) { return rms.size() == 6 ? juce::jlimit(0.0f, 1.0f, (rms[(size_t)ch] - kFloor) / -kFloor) : 0.0f; };
    juce::Path poly;
    for (int k = 0; k < 5; ++k) {
        const auto pt = at(deg[chans[k]], std::max(0.02f, r01(chans[k])));
        if (k == 0) poly.startNewSubPath(pt); else poly.lineTo(pt);
    }
    poly.closeSubPath();
    g.setColour(p.accent.withAlpha(0.28f)); g.fillPath(poly);
    g.setColour(p.accent); g.strokePath(poly, juce::PathStrokeType(1.4f));
    // phantom sources: between coherent neighbours, towards the louder one
    static const int pairs[5][2] = { { 0, 2 }, { 2, 1 }, { 1, 5 }, { 5, 4 }, { 4, 0 } };
    for (int k = 0; k < 5 && pairCorr.size() == 5 && rms.size() == 6; ++k) {
        if (pairCorr[(size_t)k] < 0.3f) continue;
        const int a1 = pairs[k][0], a2 = pairs[k][1];
        const float e1 = std::pow(10.0f, rms[(size_t)a1] / 10.0f), e2 = std::pow(10.0f, rms[(size_t)a2] / 10.0f);
        if (e1 + e2 < 1e-9f) continue;
        float d1 = deg[a1], d2 = deg[a2];
        if (a1 == 5 && a2 == 4) d2 = 250.0f;   // Rs -> Ls goes round the back
        const float angle = d1 + (d2 - d1) * e2 / (e1 + e2);
        const float lvl = juce::jlimit(0.0f, 1.0f, (10.0f * std::log10(e1 + e2) - kFloor) / -kFloor);
        const auto pt = at(angle, lvl);
        g.setColour(p.mint.withAlpha(0.35f + 0.6f * juce::jlimit(0.0f, 1.0f, pairCorr[(size_t)k])));
        g.fillEllipse(pt.x - 3.5f, pt.y - 3.5f, 7.0f, 7.0f);
    }
    // the speakers
    g.setFont(uiFont(9.0f, true));
    for (int k = 0; k < 5; ++k) {
        const int ch = chans[k];
        const auto pt = at(deg[ch], 1.0f);
        g.setColour(p.viewerText.withAlpha(0.85f));
        g.fillEllipse(pt.x - 2.5f, pt.y - 2.5f, 5.0f, 5.0f);
        const auto lp = at(deg[ch], 1.0f + 13.0f / rad);
        g.drawText(names[ch], juce::Rectangle<float>(18.0f, 11.0f).withCentre(lp), juce::Justification::centred, false);
    }
    // the LFE as a small bar in the bottom right corner (outside the circle)
    auto lfe = juce::Rectangle<float>(a.getRight() - 6.0f, a.getBottom() - a.getHeight() * 0.32f, 4.0f, a.getHeight() * 0.32f - 12.0f);
    g.setColour(p.viewerLine); g.fillRect(lfe);
    g.setColour(p.warn); g.fillRect(lfe.withTop(lfe.getBottom() - lfe.getHeight() * r01(3)));
    g.setFont(uiFont(8.5f, true)); g.setColour(p.viewerText.withAlpha(0.8f));
    g.drawText("LFE", juce::Rectangle<float>(a.getRight() - 24.0f, a.getBottom() - 11.0f, 24.0f, 11.0f), juce::Justification::centredRight, false);   // i18n: no
}

} // namespace mark
