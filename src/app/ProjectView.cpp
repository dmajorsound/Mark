#include "ProjectView.h"
#include "Lang.h"
#include <cmath>

namespace mark {

static constexpr int kHeader = 30, kStatus = 20;

ProjectView::ProjectView() {
    minusFr.setButtonText(T("-1 fr")); plusFr.setButtonText(T("+1 fr"));
    minusS.setButtonText(T("-1 s")); plusS.setButtonText(T("+1 s"));
    autoBtn.setButtonText(T("Auto"));
    closeBtn.setButtonText(juce::String::fromUTF8("\xc3\x97"));   // i18n: no (the close sign)
    minusFr.getProperties().set("hint", "Project one frame earlier against the file");
    plusFr.getProperties().set("hint", "Project one frame later against the file");
    minusS.getProperties().set("hint", "Project one second earlier against the file");
    plusS.getProperties().set("hint", "Project one second later against the file");
    autoBtn.getProperties().set("hint", "Offset back to the project's render range (no correction)");
    closeBtn.getProperties().set("hint", "Take the REAPER project off this file");
    minusFr.onClick = [this] { nudge(-1); };
    plusFr.onClick = [this] { nudge(1); };
    minusS.onClick = [this] { nudge(-(int)std::max(1.0, std::round(fps))); };
    plusS.onClick = [this] { nudge((int)std::max(1.0, std::round(fps))); };
    autoBtn.onClick = [this] { if (item) { item->rppFrames = 0; if (onChanged) onChanged(); repaint(); } };
    closeBtn.onClick = [this] { if (onClose) onClose(); };
    minusFr.setConnectedEdges(juce::Button::ConnectedOnRight); plusFr.setConnectedEdges(juce::Button::ConnectedOnLeft);
    minusS.setConnectedEdges(juce::Button::ConnectedOnRight); plusS.setConnectedEdges(juce::Button::ConnectedOnLeft);
    for (auto* b : { &minusFr, &plusFr, &minusS, &plusS, &autoBtn, &closeBtn }) { b->setWantsKeyboardFocus(false); addAndMakeVisible(*b); }
    startTimerHz(30);
}

void ProjectView::setItem(Item* it, double f) {
    if (it != item) scrollTracks = 0;
    item = it; fps = f;
    repaint();
}

double ProjectView::offsetSeconds() const {
    if (!item || !item->rpp) return 0.0;
    return item->rpp->renderStart + item->rppFrames / std::max(1.0, fps);
}

void ProjectView::nudge(int frames) {
    if (!item) return;
    item->rppFrames += frames;
    if (onChanged) onChanged();
    repaint();
}

// the viewer's playhead and view move: repaint only when something changed
void ProjectView::timerCallback() {
    if (!isShowing() || !item || !item->rpp) return;
    const double t = getTime ? getTime() : 0.0, v0 = getVisibleStart ? getVisibleStart() : 0.0, len = getVisibleLength ? getVisibleLength() : 1.0;
    if (t == lastTime && v0 == lastV0 && len == lastLen) return;
    lastTime = t; lastV0 = v0; lastLen = len;
    repaint();
}

juce::Rectangle<int> ProjectView::lanesArea() const { return getLocalBounds().withTrimmedTop(kHeader + kStatus).withTrimmedBottom(4); }
int ProjectView::laneH() const {
    const int n = item && item->rpp ? std::max(1, (int)item->rpp->tracks.size()) : 1;
    return juce::jlimit(16, 30, lanesArea().getHeight() / n);   // small tracks down to 16 px, then the wheel scrolls
}

float ProjectView::xOfFile(double t) const {
    const auto ax = getTimeAxis ? getTimeAxis() : juce::Range<float>(0.0f, (float)getWidth());
    const double v0 = getVisibleStart ? getVisibleStart() : 0.0, len = std::max(1e-6, getVisibleLength ? getVisibleLength() : 1.0);
    return ax.getStart() + (float)((t - v0) / len) * ax.getLength();
}
double ProjectView::fileOfX(float x) const {
    const auto ax = getTimeAxis ? getTimeAxis() : juce::Range<float>(0.0f, (float)getWidth());
    const double v0 = getVisibleStart ? getVisibleStart() : 0.0, len = getVisibleLength ? getVisibleLength() : 1.0;
    return v0 + (double)((x - ax.getStart()) / std::max(1.0f, ax.getLength())) * len;
}

juce::String ProjectView::tc(double sec, bool sign) const {
    const juce::String s(formatTimecode(std::abs(sec), fps));
    return sign ? (sec < 0 ? "-" : "+") + s : s;
}

void ProjectView::resized() {
    auto h = getLocalBounds().removeFromTop(kHeader).reduced(10, 4);
    closeBtn.setBounds(h.removeFromRight(26)); h.removeFromRight(10);
    const int aw = juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), autoBtn.getButtonText()) + 24;
    autoBtn.setBounds(h.removeFromRight(aw)); h.removeFromRight(8);
    plusS.setBounds(h.removeFromRight(48)); minusS.setBounds(h.removeFromRight(48)); h.removeFromRight(6);
    plusFr.setBounds(h.removeFromRight(52)); minusFr.setBounds(h.removeFromRight(52));
}

void ProjectView::paint(juce::Graphics& g) {
    const auto& p = pal();
    g.setColour(p.viewer); g.fillRoundedRectangle(getLocalBounds().toFloat(), 10.0f);
    g.setColour(p.viewerLine); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 10.0f, 1.0f);
    if (!item || !item->rpp) return;
    const RppProject& pr = *item->rpp;
    const double off = offsetSeconds();
    const double t = getTime ? getTime() : 0.0;
    const double proj = t + off;   // the playhead in project time

    // header: the project's name; the offset buttons are on the right
    {
        auto h = getLocalBounds().removeFromTop(kHeader).reduced(12, 0);
        h.setRight(minusFr.getX() - 12);
        g.setFont(uiFont(12.5f, true)); g.setColour(p.viewerText);
        const juce::String name = "REAPER · "_u + item->rppFile.getFileName();   // i18n: no
        const int nw = std::min(h.getWidth(), juce::GlyphArrangement::getStringWidthInt(uiFont(12.5f, true), name) + 8);
        g.drawText(name, h.removeFromLeft(nw), juce::Justification::centredLeft, true);
        // the count only when it fits whole
        const juce::String cnt = TF("{1} tracks, {2} items", (int)pr.tracks.size(), pr.itemCount());
        g.setFont(uiFont(11.5f)); g.setColour(p.viewerText.withAlpha(0.6f));
        if (juce::GlyphArrangement::getStringWidthInt(uiFont(11.5f), cnt) + 10 <= h.getWidth())
            g.drawText(cnt, h.withTrimmedLeft(10), juce::Justification::centredLeft, false);
    }
    // status: project timecode, the offset and where it comes from, the items playing now
    juce::StringArray now;
    for (const auto& tr : pr.tracks)
        for (const auto& it : tr.items)
            if (!it.muted && proj >= it.position && proj < it.position + it.length) now.addIfNotAlreadyThere(juce::String::fromUTF8(it.name.c_str()));
    const auto la = lanesArea();
    const int lh = laneH();
    const int visible = std::max(1, la.getHeight() / lh);
    scrollTracks = juce::jlimit(0, std::max(0, (int)pr.tracks.size() - visible), scrollTracks);
    {
        auto st = getLocalBounds().withTrimmedTop(kHeader).removeFromTop(kStatus).reduced(12, 0);
        // more tracks than room: how far down (right)
        if ((int)pr.tracks.size() > visible) {
            const juce::String note = TF("tracks {1}-{2} of {3} · scroll", scrollTracks + 1, std::min((int)pr.tracks.size(), scrollTracks + visible), (int)pr.tracks.size());
            g.setFont(uiFont(10.5f)); g.setColour(p.viewerText.withAlpha(0.6f));
            const int nw = juce::GlyphArrangement::getStringWidthInt(uiFont(10.5f), note) + 8;
            g.drawText(note, st.removeFromRight(nw), juce::Justification::centredRight, false);
            st.removeFromRight(10);
        }
        g.setFont(monoFont(11.5f, false)); g.setColour(p.mint);
        const juce::String a = TF("RPP {1}", tc(pr.projectTcOffset + proj));
        const int aw = juce::GlyphArrangement::getStringWidthInt(monoFont(11.5f, false), a) + 16;
        g.drawText(a, st.removeFromLeft(aw), juce::Justification::centredLeft, false);
        const juce::String src = T(juce::String(pr.renderSource));
        const juce::String b = TF("offset {1} ({2})", tc(off, true), item->rppFrames == 0 ? src : TF("{1}, corrected", src));
        g.setFont(uiFont(11.5f)); g.setColour(p.viewerText.withAlpha(0.75f));
        const int bw = juce::GlyphArrangement::getStringWidthInt(uiFont(11.5f), b) + 16;
        g.drawText(b, st.removeFromLeft(bw), juce::Justification::centredLeft, true);
        if (!now.isEmpty()) {
            g.setColour(p.viewerText);
            g.drawText(TF("now: {1}", now.joinIntoString(", ")), st, juce::Justification::centredLeft, true);
        }
    }
    // the tracks: one lane each, the items as blocks; the items under the playhead lit
    const auto ax = getTimeAxis ? getTimeAxis() : juce::Range<float>((float)la.getX(), (float)la.getRight());
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(la);
    for (int k = 0; k < visible && scrollTracks + k < (int)pr.tracks.size(); ++k) {
        const auto& tr = pr.tracks[(size_t)(scrollTracks + k)];
        const auto lane = juce::Rectangle<int>(la.getX(), la.getY() + k * lh, la.getWidth(), lh);
        g.setColour(p.viewerLine.withAlpha(0.5f)); g.fillRect(lane.getX() + 10, lane.getBottom() - 1, lane.getWidth() - 20, 1);
        for (const auto& it : tr.items) {
            const float x0 = xOfFile(it.position - off), x1 = xOfFile(it.position + it.length - off);
            if (x1 < ax.getStart() || x0 > ax.getEnd()) continue;
            auto r = juce::Rectangle<float>(std::max(x0, ax.getStart()), (float)lane.getY() + 2.0f, std::min(x1, ax.getEnd()) - std::max(x0, ax.getStart()), (float)lh - 4.0f);
            if (r.getWidth() < 1.0f) r.setWidth(1.0f);
            const bool playing = !it.muted && proj >= it.position && proj < it.position + it.length;
            g.setColour(it.muted ? p.viewerLine.withAlpha(0.35f) : playing ? p.accent.withAlpha(0.55f) : p.viewerText.withAlpha(0.16f));
            g.fillRoundedRectangle(r, 3.0f);
            g.setColour(playing ? p.accent : p.viewerText.withAlpha(it.muted ? 0.25f : 0.35f));
            g.drawRoundedRectangle(r.reduced(0.5f), 3.0f, playing ? 1.6f : 1.0f);
            if (r.getWidth() > 40.0f && lh >= 18) {
                g.setFont(uiFont(10.5f)); g.setColour(p.viewerText.withAlpha(it.muted ? 0.45f : 0.9f));
                g.drawText(juce::String::fromUTF8(it.name.c_str()), r.reduced(5.0f, 0.0f), juce::Justification::centredLeft, true);
            }
        }
        // the track's name, on the left of its lane (folders indented)
        const juce::String tn = juce::String::fromUTF8(tr.name.c_str()).isNotEmpty() ? juce::String::fromUTF8(tr.name.c_str()) : TF("Track {1}", scrollTracks + k + 1);
        g.setFont(uiFont(10.5f, true));
        const int indent = std::min(3, tr.depth) * 8;
        const float tw = (float)juce::GlyphArrangement::getStringWidthInt(uiFont(10.5f, true), tn) + 12.0f;
        // in the column left of the time axis (the viewer's scale column); items never lie under it
        const float colW = ax.getStart() - (float)la.getX() - 14.0f - (float)indent;
        auto nr = juce::Rectangle<float>((float)la.getX() + 12.0f + indent, (float)lane.getY() + 2.0f, std::min(tw, colW), (float)lh - 4.0f);
        g.setColour(p.viewer); g.fillRect(juce::Rectangle<float>((float)la.getX(), (float)lane.getY(), ax.getStart() - (float)la.getX(), (float)lh));
        g.setColour(p.viewerText.withAlpha(0.8f));
        g.drawText(tn, nr, juce::Justification::centredLeft, true);
    }
    // project markers and regions (thin lines), then the playhead
    for (const auto& m : pr.markers) {
        const float x = xOfFile(m.position - off);
        if (x < ax.getStart() || x > ax.getEnd()) continue;
        g.setColour(p.coral.withAlpha(0.7f)); g.fillRect(x, (float)la.getY(), 1.0f, (float)la.getHeight());
    }
    const float px = xOfFile(t);
    if (px >= ax.getStart() && px <= ax.getEnd()) { g.setColour(p.mint); g.fillRect(px - 1.0f, (float)la.getY(), 2.0f, (float)la.getHeight()); }
}

void ProjectView::mouseDown(const juce::MouseEvent& e) {
    if (item && item->rpp && lanesArea().contains(e.getPosition()) && onSeek) onSeek(std::max(0.0, fileOfX((float)e.x)));
}
void ProjectView::mouseDrag(const juce::MouseEvent& e) { mouseDown(e); }
void ProjectView::mouseMove(const juce::MouseEvent& e) {
    getProperties().set("hint", lanesArea().contains(e.getPosition())
        ? "REAPER project · its items on the file's time line; lit: what plays now. Click: playhead here. Scroll: more tracks"_u
        : "REAPER project of this file · the sound stays the file's. The offset comes from the project's render range; correct it with the frame and second buttons"_u);
}
void ProjectView::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) {
    if (!item || !item->rpp) return;
    scrollTracks -= (int)std::round(w.deltaY * 8.0f);
    repaint();
}

} // namespace mark
