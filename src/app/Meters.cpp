#include "Lang.h"
#include "Meters.h"
#include "Theme.h"
#include <cmath>

namespace mark {

static constexpr float kFloor = -60.0f;   // the bottom of the scale

int Meters::preferredWidth() const { return 34 + channels * 14 + (channels - 1) * 3 + 8; }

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

} // namespace mark
