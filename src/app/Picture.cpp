#include "Picture.h"
#include "Theme.h"
#include <condition_variable>
#include <map>

namespace mark {

// ---------------------------------------------------------------------------------------------------------------------
juce::var Reel::toVar() const {
    auto* o = new juce::DynamicObject();
    o->setProperty("offsetFrames", offsetFrames);
    juce::Array<juce::var> cs;
    for (const auto& c : clips) {
        auto* co = new juce::DynamicObject();
        co->setProperty("file", c.file.getFullPathName());
        co->setProperty("at", c.at);
        co->setProperty("byTimecode", c.byTimecode);
        cs.add(juce::var(co));
    }
    o->setProperty("clips", cs);
    return juce::var(o);
}

std::shared_ptr<Reel> Reel::fromVar(const juce::var& v) {
    auto r = std::make_shared<Reel>();
    if (!v.isObject()) return r;
    r->offsetFrames = (int)v["offsetFrames"];
    if (auto* a = v["clips"].getArray())
        for (auto& c : *a) {
            ReelClip rc;
            rc.file = juce::File(c["file"].toString());
            rc.at = (double)c["at"];
            rc.byTimecode = (bool)c["byTimecode"];
            VideoReader rd; std::string err;
            if (rd.open(rc.file.getFullPathName().toStdString(), err)) rc.info = rd.info();
            else rc.error = rc.file.existsAsFile() ? juce::String(err) : juce::String("missing");
            r->clips.push_back(rc);
        }
    return r;
}

void addClip(Reel& reel, const juce::File& f, double fileTcStart, double fileLength) {
    // the same file again (re-exported, or found again after it was missing): it replaces the old entry
    reel.clips.erase(std::remove_if(reel.clips.begin(), reel.clips.end(), [&](const ReelClip& c) { return c.file == f; }), reel.clips.end());
    ReelClip c;
    c.file = f;
    VideoReader rd; std::string err;
    if (!rd.open(f.getFullPathName().toStdString(), err)) { c.error = err; reel.clips.push_back(c); return; }
    c.info = rd.info();
    const double byTc = c.info.tcStart - fileTcStart;
    // its timecode places it on (or close to) the file: use it. Else after the last clip.
    if (c.info.tcStart >= 0 && byTc > -c.info.duration && byTc < fileLength + 600.0) { c.at = byTc; c.byTimecode = true; }
    else c.at = reel.end();
    reel.clips.push_back(c);
}

// ---------------------------------------------------------------------------------------------------------------------
// decodes in the background: the newest request wins
struct PictureView::Server : juce::Thread {
    struct Req { double t = 0; std::vector<ReelClip> clips; int offsetFrames = 0; double fps = 25; int w = 640, h = 360; };
    std::mutex m;
    std::condition_variable cv;
    bool pending = false;
    Req req;
    std::mutex readMutex;
    std::map<juce::String, std::unique_ptr<VideoReader>> readers;
    VideoFrame vf;
    std::function<void(juce::Image, juce::String, double)> deliver;

    Server() : juce::Thread("MARK picture") {}
    ~Server() override { signalThreadShouldExit(); cv.notify_all(); stopThread(3000); }
    void post(Req r) { { std::lock_guard<std::mutex> l(m); req = std::move(r); pending = true; } cv.notify_all(); }

    void render(const Req& r, juce::Image& img, juce::String& name, double& shownT) {
        std::lock_guard<std::mutex> l(readMutex);
        img = juce::Image(); name.clear(); shownT = r.t;
        const double t = r.t - r.offsetFrames / std::max(1.0, r.fps);
        int idx = -1;
        for (int i = (int)r.clips.size() - 1; i >= 0; --i) {
            const auto& c = r.clips[(size_t)i];
            if (c.error.isEmpty() && t >= c.at && t < c.at + c.info.duration) { idx = i; break; }
        }
        if (idx < 0) return;
        const auto& c = r.clips[(size_t)idx];
        name = c.file.getFileName();
        auto& rd = readers[c.file.getFullPathName()];
        if (!rd) {
            rd = std::make_unique<VideoReader>();
            std::string err;
            if (!rd->open(c.file.getFullPathName().toStdString(), err)) { rd.reset(); return; }
        }
        if (!rd->frameAt(t - c.at, r.w, r.h, vf) || vf.width <= 0) return;
        img = juce::Image(juce::Image::ARGB, vf.width, vf.height, false);
        juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < vf.height; ++y)
            std::memcpy(bd.getLinePointer(y), vf.bgra.data() + (size_t)y * (size_t)vf.width * 4, (size_t)vf.width * 4);
    }

    void run() override {
        while (!threadShouldExit()) {
            Req r;
            {
                std::unique_lock<std::mutex> l(m);
                cv.wait_for(l, std::chrono::milliseconds(200), [this] { return pending || threadShouldExit(); });
                if (!pending) continue;
                r = req; pending = false;
            }
            juce::Image img; juce::String name; double t = 0;
            render(r, img, name, t);
            if (deliver) deliver(img, name, t);
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------------
PictureView::PictureView() : server(std::make_unique<Server>()) {
    juce::Component::SafePointer<PictureView> self(this);
    server->deliver = [self](juce::Image img, juce::String name, double t) {
        juce::MessageManager::callAsync([self, img, name, t] {
            if (!self) return;
            self->frame = img; self->frameClip = name; self->frameTime = t;
            self->repaint(self->pictureArea());
        });
    };
    server->startThread();
    addBtn.getProperties().set("hint", "Add video clips · or drop them here. Clips with a source timecode go to their place"_u);
    minus.getProperties().set("hint", "Picture one frame earlier");
    plus.getProperties().set("hint", "Picture one frame later");
    addBtn.onClick = [this] { chooseFiles(); };
    minus.onClick = [this] { if (reel) { --reel->offsetFrames; changed(); } };
    plus.onClick = [this] { if (reel) { ++reel->offsetFrames; changed(); } };
    for (auto* b : { &addBtn, &minus, &plus }) addAndMakeVisible(*b);
    minus.setConnectedEdges(juce::Button::ConnectedOnRight);
    plus.setConnectedEdges(juce::Button::ConnectedOnLeft);
    startTimerHz(50);
}

PictureView::~PictureView() { stopTimer(); server.reset(); }

void PictureView::setReel(std::shared_ptr<Reel> r, double fileLength, double tcStart, double f) {
    reel = std::move(r); length = fileLength; tc0 = tcStart; fps = f;
    frame = juce::Image(); frameClip.clear(); lastShown = -1.0;
    repaint();
}

void PictureView::chooseFiles() {
    if (!reel) return;
    auto fc = std::make_shared<juce::FileChooser>("Add video clips", juce::File(), "*.mov;*.mp4;*.mxf;*.m4v;*.avi;*.mkv");
    juce::Component::SafePointer<PictureView> self(this);
    fc->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                    [self, fc](const juce::FileChooser& c) {
                        if (!self) return;
                        juce::StringArray paths;
                        for (auto& f : c.getResults()) paths.add(f.getFullPathName());
                        self->addFiles(paths);
                    });
}

void PictureView::addFiles(const juce::StringArray& paths) {
    if (!reel) return;
    juce::StringArray sorted(paths); sorted.sortNatural();
    // clips with a source timecode first (they know their place), then the others one after the other behind them
    juce::StringArray timed, untimed;
    for (auto& p : sorted) {
        VideoReader rd; std::string err;
        (rd.open(p.toStdString(), err) && rd.info().tcStart >= 0 ? timed : untimed).add(p);
    }
    for (auto& p : timed) addClip(*reel, juce::File(p), tc0, length);
    for (auto& p : untimed) addClip(*reel, juce::File(p), tc0, length);
    changed();
}

void PictureView::changed() {
    lastShown = -1.0;
    if (onReelChanged) onReelChanged();
    repaint();
}

juce::Rectangle<int> PictureView::pictureArea() const { return getLocalBounds().withTrimmedBottom(56 + 46); }
juce::Rectangle<int> PictureView::stripArea() const { return getLocalBounds().withTrimmedBottom(46).removeFromBottom(56).reduced(10, 6); }

double PictureView::xToTime(int x) const {
    const auto s = stripArea();
    const double span = std::max({ length, reel ? reel->end() : 0.0, 1.0 });
    return juce::jlimit(0.0, span, (double)(x - s.getX()) / std::max(1, s.getWidth()) * span);
}
int PictureView::timeToX(double t) const {
    const auto s = stripArea();
    const double span = std::max({ length, reel ? reel->end() : 0.0, 1.0 });
    return s.getX() + (int)std::lround(t / span * s.getWidth());
}

int PictureView::clipUnder(juce::Point<int> p) const {
    if (!reel || !stripArea().contains(p)) return -1;
    for (int i = (int)reel->clips.size() - 1; i >= 0; --i) {
        const auto& c = reel->clips[(size_t)i];
        if (p.x >= timeToX(c.at) && p.x <= timeToX(c.at + c.info.duration)) return i;
    }
    return -1;
}

void PictureView::request(double t) {
    if (!reel) return;
    Server::Req r;
    r.t = t; r.clips = reel->clips; r.offsetFrames = reel->offsetFrames; r.fps = fps;
    const auto a = pictureArea();
    const float sc = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() ? (float)juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->scale : 1.0f;
    r.w = std::max(64, (int)(a.getWidth() * sc)); r.h = std::max(36, (int)(a.getHeight() * sc));
    server->post(std::move(r));
}

void PictureView::renderNowForTests(double t) {
    if (!reel) return;
    Server::Req r;
    r.t = t; r.clips = reel->clips; r.offsetFrames = reel->offsetFrames; r.fps = fps;
    r.w = std::max(64, pictureArea().getWidth()); r.h = std::max(36, pictureArea().getHeight());
    server->render(r, frame, frameClip, frameTime);
    lastShown = t;
}

void PictureView::timerCallback() {
    if (!isShowing() || !getTime || !reel) return;
    const double t = getTime();
    if (std::abs(t - lastShown) < 1e-4) return;
    lastShown = t;
    request(t);
    repaint(stripArea().expanded(2));
    repaint(pictureArea().removeFromTop(40));
}

void PictureView::resized() {
    auto row = getLocalBounds().removeFromBottom(46).reduced(10, 7);
    addBtn.setBounds(row.removeFromLeft(130));
    plus.setBounds(row.removeFromRight(64));
    minus.setBounds(row.removeFromRight(64));
    lastShown = -1.0;
}

void PictureView::paint(juce::Graphics& g) {
    const auto& p = pal();
    g.fillAll(p.pn);
    // ---- the picture ----
    auto pa = pictureArea();
    g.setColour(juce::Colours::black); g.fillRect(pa);
    const double t = frameTime >= 0 ? frameTime : (getTime ? getTime() : 0.0);
    if (frame.isValid()) {
        const auto r = juce::Rectangle<float>((float)frame.getWidth(), (float)frame.getHeight());
        const float sc = std::min(pa.getWidth() / r.getWidth(), pa.getHeight() / r.getHeight());
        const auto dst = r.withSize(r.getWidth() * sc, r.getHeight() * sc).withCentre(pa.getCentre().toFloat());
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImage(frame, dst);
    } else {
        g.setFont(uiFont(13.0f)); g.setColour(juce::Colour(0xff8a8f98));
        const juce::String msg = !reel ? juce::String("Select a file first.")
                               : reel->clips.empty() ? juce::String("Drop video clips here, or Add clips. Clips with a source timecode go to their place.")
                                                     : juce::String("No picture here");
        g.drawFittedText(msg, pa.reduced(30), juce::Justification::centred, 3);
    }
    // the master's timecode and the clip's name on top of the picture
    {
        auto top = pa.removeFromTop(34).reduced(10, 6);
        const double tt = getTime ? getTime() : t;
        const juce::String tc(formatTimecode(tc0 + tt, fps));
        g.setFont(monoFont(13.0f));
        const int tw = juce::GlyphArrangement::getStringWidthInt(monoFont(13.0f), tc) + 16;
        g.setColour(juce::Colours::black.withAlpha(0.6f)); g.fillRoundedRectangle(top.removeFromLeft(tw).toFloat(), 5.0f);
        g.setColour(juce::Colours::white); g.drawText(tc, top.withX(top.getX() - tw).withWidth(tw), juce::Justification::centred, false);
        if (frameClip.isNotEmpty()) {
            g.setFont(uiFont(12.0f));
            const int nw = std::min(top.getWidth() - 10, juce::GlyphArrangement::getStringWidthInt(uiFont(12.0f), frameClip) + 16);
            if (nw > 40) {
                auto nr = top.removeFromRight(nw);
                g.setColour(juce::Colours::black.withAlpha(0.6f)); g.fillRoundedRectangle(nr.toFloat(), 5.0f);
                g.setColour(juce::Colours::white); g.drawText(frameClip, nr.reduced(8, 0), juce::Justification::centred, true);
            }
        }
    }
    // ---- the reel ----
    auto s = stripArea();
    g.setColour(p.tb); g.fillRoundedRectangle(s.toFloat(), 6.0f);
    g.setColour(p.ln); g.drawRoundedRectangle(s.toFloat().reduced(0.5f), 6.0f, 1.0f);
    if (reel) {
        for (size_t i = 0; i < reel->clips.size(); ++i) {
            const auto& c = reel->clips[i];
            const int x0 = timeToX(c.at), x1 = std::max(x0 + 3, timeToX(c.at + c.info.duration));
            auto cr = juce::Rectangle<int>(x0, s.getY() + 6, x1 - x0, s.getHeight() - 12).getIntersection(s);
            if (cr.isEmpty()) continue;
            const juce::Colour fill = !c.error.isEmpty() ? p.fail.withAlpha(0.35f) : (c.byTimecode ? p.accent.withAlpha(p.dark ? 0.55f : 0.45f) : p.btnHi);
            g.setColour(fill); g.fillRoundedRectangle(cr.toFloat(), 4.0f);
            g.setColour(c.byTimecode ? p.accent : p.ln); g.drawRoundedRectangle(cr.toFloat().reduced(0.5f), 4.0f, 1.0f);
            if (cr.getWidth() > 36) {
                g.setColour(p.ink); g.setFont(uiFont(11.0f));
                g.drawText(c.file.getFileNameWithoutExtension(), cr.reduced(6, 0), juce::Justification::centredLeft, true);
            }
        }
        const double tt = getTime ? getTime() : 0.0;
        const int px = timeToX(tt);
        g.setColour(p.mint); g.fillRect(px - 1, s.getY() + 2, 2, s.getHeight() - 4);
        // the master's length as a thin line under the clips
        g.setColour(p.mu.withAlpha(0.5f));
        g.fillRect(timeToX(0), s.getBottom() - 4, timeToX(length) - timeToX(0), 2);
    }
    // the sync offset between the two buttons' row
    {
        auto row = getLocalBounds().removeFromBottom(46).reduced(10, 7);
        row.removeFromLeft(140); row.removeFromRight(128 + 10);
        g.setFont(uiFont(12.0f)); g.setColour(p.mu);
        const juce::String off = reel ? "Picture sync " + juce::String(reel->offsetFrames > 0 ? "+" : "") + juce::String(reel->offsetFrames) + " fr" : juce::String();
        g.drawText(off, row, juce::Justification::centredRight, true);
    }
}

void PictureView::mouseDown(const juce::MouseEvent& e) {
    if (!reel) return;
    const auto pt = e.getPosition();
    const int ci = clipUnder(pt);
    if (e.mods.isPopupMenu()) {
        if (ci < 0) return;
        juce::PopupMenu m;
        const auto& c = reel->clips[(size_t)ci];
        m.addItem(1, "Place by its timecode" + (c.info.tcStart >= 0 ? " (" + juce::String(c.info.tcString) + ")" : juce::String()), c.info.tcStart >= 0);
        m.addItem(2, "Move to the playhead");
        m.addSeparator();
        m.addItem(3, "Remove from the reel");
        juce::Component::SafePointer<PictureView> self(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [self, ci](int cmd) {
            if (!self || !self->reel || ci >= (int)self->reel->clips.size()) return;
            auto& c = self->reel->clips[(size_t)ci];
            if (cmd == 1) { c.at = c.info.tcStart - self->tc0; c.byTimecode = true; }
            else if (cmd == 2 && self->getTime) { c.at = self->getTime(); c.byTimecode = false; }
            else if (cmd == 3) self->reel->clips.erase(self->reel->clips.begin() + ci);
            else return;
            self->changed();
        });
        return;
    }
    if (ci >= 0 && e.mods.isShiftDown() == false && stripArea().contains(pt)) {
        dragClip = ci; dragFrom = xToTime(pt.x); dragAt0 = reel->clips[(size_t)ci].at;
        return;
    }
    if (stripArea().contains(pt)) { scrubbing = true; if (onSeek) onSeek(xToTime(pt.x)); }
}

void PictureView::mouseDrag(const juce::MouseEvent& e) {
    if (!reel) return;
    if (dragClip >= 0 && dragClip < (int)reel->clips.size()) {
        if (e.getDistanceFromDragStart() < 3) return;
        auto& c = reel->clips[(size_t)dragClip];
        double at = dragAt0 + xToTime(e.getPosition().x) - dragFrom;
        at = std::round(at * fps) / fps;   // whole frames
        // snap to the end of another clip
        for (size_t i = 0; i < reel->clips.size(); ++i) {
            if ((int)i == dragClip) continue;
            const double end = reel->clips[i].at + reel->clips[i].info.duration;
            if (std::abs(timeToX(at) - timeToX(end)) < 8) at = end;
        }
        c.at = at; c.byTimecode = false;
        repaint();
    } else if (scrubbing && onSeek) onSeek(xToTime(e.getPosition().x));
}

void PictureView::mouseUp(const juce::MouseEvent& e) {
    if (dragClip >= 0) {
        if (e.getDistanceFromDragStart() < 3) { if (onSeek) onSeek(xToTime(e.getPosition().x)); }
        else changed();
    }
    dragClip = -1; scrubbing = false;
}

// ---------------------------------------------------------------------------------------------------------------------
PictureWindow::PictureWindow() : juce::DocumentWindow("MARK Picture", pal().pn, closeButton | minimiseButton) {
    setUsingNativeTitleBar(true);
    pv = new PictureView();
    setContentOwned(pv, false);
    setResizable(true, false);
    setResizeLimits(420, 300, 4000, 3000);
    centreWithSize(960, 640);
}

} // namespace mark
