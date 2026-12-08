#include "Picture.h"
#include "Lang.h"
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
        co->setProperty("locked", c.locked);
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
            rc.locked = (bool)c["locked"];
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

    Server() : juce::Thread("MARK picture")   /* i18n: no */ {}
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
    minus.onClick = [this] { if (reel) { --reel->offsetFrames; showOffset(); changed(); } };
    plus.onClick = [this] { if (reel) { ++reel->offsetFrames; showOffset(); changed(); } };
    // whole seconds: as many frames as the frame rate has (25 at 25 fps, 24 at 23.976)
    minusSec.getProperties().set("hint", "Picture one second earlier");
    plusSec.getProperties().set("hint", "Picture one second later");
    minusSec.onClick = [this] { if (reel) { reel->offsetFrames -= (int)std::max(1.0, std::round(fps)); showOffset(); changed(); } };
    plusSec.onClick = [this] { if (reel) { reel->offsetFrames += (int)std::max(1.0, std::round(fps)); showOffset(); changed(); } };
    for (auto* b : { &minusSec, &plusSec }) addAndMakeVisible(*b);
    minusSec.setConnectedEdges(juce::Button::ConnectedOnRight);
    plusSec.setConnectedEdges(juce::Button::ConnectedOnLeft);
    // TC offset: the whole picture shifted against the audio, e.g. 01:00:00:00 or -00:00:00:12 (+ = picture later)
    offsetLabel.setJustificationType(juce::Justification::centredRight);
    offsetLabel.setFont(uiFont(12.0f));
    offsetField.setFont(monoFont(13.0f, false));
    offsetField.setJustification(juce::Justification::centred);
    offsetField.setInputRestrictions(14, "0123456789:;.+-");
    offsetField.getProperties().set("hint", "Picture offset against the audio as timecode, e.g. 01:00:00:00 or -00:00:00:12 (+ = picture later). Enter to set");
    offsetLabel.getProperties().set("hint", "Picture offset against the audio as timecode, e.g. 01:00:00:00 or -00:00:00:12 (+ = picture later). Enter to set");
    offsetField.onReturnKey = [this] { takeOffset(); offsetField.giveAwayKeyboardFocus(); };
    offsetField.onFocusLost = [this] { takeOffset(); };
    offsetField.onEscapeKey = [this] { showOffset(); offsetField.giveAwayKeyboardFocus(); };
    addAndMakeVisible(offsetLabel);
    addAndMakeVisible(offsetField);
    shareBtn.setClickingTogglesState(true);
    shareBtn.getProperties().set("hint", "One picture for every file of the session: each file plays against this reel (switch off: every file has its own)");
    shareBtn.onClick = [this] { if (onShareChanged) onShareChanged(shareBtn.getToggleState()); };
    for (auto* b : { &addBtn, &minus, &plus, &shareBtn }) addAndMakeVisible(*b);
    minus.setConnectedEdges(juce::Button::ConnectedOnRight);
    plus.setConnectedEdges(juce::Button::ConnectedOnLeft);
    startTimerHz(50);
}

PictureView::~PictureView() { stopTimer(); server.reset(); }

void PictureView::setReel(std::shared_ptr<Reel> r, double fileLength, double tcStart, double f) {
    reel = std::move(r); length = fileLength; tc0 = tcStart; fps = f;
    frame = juce::Image(); frameClip.clear(); lastShown = -1.0;
    showOffset();
    repaint();
}

void PictureView::chooseFiles() {
    if (!reel) return;
    auto fc = std::make_shared<juce::FileChooser>(T("Add video clips"), juce::File(), "*.mov;*.mp4;*.mxf;*.m4v;*.avi;*.mkv");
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
    // left: Add clips, Same picture; right: TC offset, [-1 fr +1 fr] [-1 s +1 s]. A narrow window drops the
    // "TC offset" label first, then shortens the buttons, so nothing overlaps
    const bool wide = row.getWidth() >= 130 + 8 + 220 + 16 + 76 + 138 + 8 + 4 * 56;
    const int share = row.getWidth() >= 130 + 8 + 220 + 16 + 138 + 8 + 4 * 56 ? 220 : 160;
    addBtn.setBounds(row.removeFromLeft(row.getWidth() >= 130 + 8 + share + 16 + 120 + 8 + 4 * 44 ? 130 : 100));
    row.removeFromLeft(8);
    shareBtn.setBounds(row.removeFromLeft(share));
    row.removeFromLeft(16);
    const int bw = juce::jlimit(40, 56, (row.getWidth() - 120 - 8 - 6) / 4);
    plusSec.setBounds(row.removeFromRight(bw));    // seconds pair on the right
    minusSec.setBounds(row.removeFromRight(bw));
    row.removeFromRight(6);
    plus.setBounds(row.removeFromRight(bw));       // frames pair first
    minus.setBounds(row.removeFromRight(bw));
    row.removeFromRight(8);
    offsetField.setBounds(row.removeFromRight(juce::jmin(138, row.getWidth())));
    offsetLabel.setVisible(wide);
    if (wide) offsetLabel.setBounds(row.removeFromRight(76));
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
        const juce::String msg = T(!reel ? "Select a file first."
                                 : reel->clips.empty() ? "Drop video clips here, or Add clips. Clips with a source timecode go to their place."
                                                       : "No picture here");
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
            auto textArea = cr.reduced(6, 0);
            if (c.locked && cr.getWidth() > 22) {   // a small padlock at the right end
                auto lk = textArea.removeFromRight(12).withSizeKeepingCentre(10, 12).toFloat();
                g.setColour(p.ink);
                g.drawRoundedRectangle(lk.withTrimmedTop(5.0f), 1.5f, 1.2f);
                juce::Path shackle; shackle.addCentredArc(lk.getCentreX(), lk.getY() + 5.0f, 3.0f, 3.5f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
                g.strokePath(shackle, juce::PathStrokeType(1.2f));
                textArea.removeFromRight(4);
            }
            if (cr.getWidth() > 36) {
                g.setColour(p.ink); g.setFont(uiFont(11.0f));
                g.drawText(c.file.getFileNameWithoutExtension(), textArea, juce::Justification::centredLeft, true);
            }
        }
        const double tt = getTime ? getTime() : 0.0;
        const int px = timeToX(tt);
        g.setColour(p.mint); g.fillRect(px - 1, s.getY() + 2, 2, s.getHeight() - 4);
        // the master's length as a thin line under the clips
        g.setColour(p.mu.withAlpha(0.5f));
        g.fillRect(timeToX(0), s.getBottom() - 4, timeToX(length) - timeToX(0), 2);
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
        m.addItem(1, T("Place by its timecode") + (c.info.tcStart >= 0 ? " (" + juce::String(c.info.tcString) + ")" : juce::String()), c.info.tcStart >= 0);
        m.addItem(4, T("Start at timecode ..."), !c.locked);
        m.addItem(2, T("Move to the playhead"), !c.locked);
        m.addItem(5, T(c.locked ? "Unlock (can be moved again)" : "Lock (cannot be moved)"));
        m.addSeparator();
        m.addItem(3, T("Remove from the reel"), !c.locked);
        juce::Component::SafePointer<PictureView> self(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [self, ci](int cmd) {
            if (!self || !self->reel || ci >= (int)self->reel->clips.size()) return;
            auto& c = self->reel->clips[(size_t)ci];
            if (cmd == 1 && !c.locked) { c.at = c.info.tcStart - self->tc0; c.byTimecode = true; }
            else if (cmd == 2 && self->getTime) { c.at = self->getTime(); c.byTimecode = false; }
            else if (cmd == 3) self->reel->clips.erase(self->reel->clips.begin() + ci);
            else if (cmd == 5) c.locked = !c.locked;
            else if (cmd == 4) { self->askTimecode(ci); return; }
            else return;
            self->changed();
        });
        return;
    }
    if (ci >= 0 && !reel->clips[(size_t)ci].locked && e.mods.isShiftDown() == false && stripArea().contains(pt)) {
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

// the offset in whole frames, shown as timecode with a sign
void PictureView::showOffset() {
    offsetField.setEnabled(reel != nullptr);
    if (!reel) { offsetField.setText({}, false); return; }
    const double fr = std::max(1.0, std::round(fps));
    const int n = reel->offsetFrames;
    offsetField.setText((n < 0 ? "-" : "+") + juce::String(formatTimecode(std::abs(n) / fr, fr)), false);
}

// hh:mm:ss:ff with an optional sign; fewer fields count from the right (ss:ff, mm:ss:ff); bad input: back to the value
void PictureView::takeOffset() {
    if (!reel) return;
    juce::String t = offsetField.getText().trim();
    const bool neg = t.startsWithChar('-');
    t = t.trimCharactersAtStart("+-");
    juce::StringArray f;
    f.addTokens(t, ":;.", "");
    f.removeEmptyStrings();
    if (f.isEmpty() || f.size() > 4) { showOffset(); return; }
    while (f.size() < 4) f.insert(0, "0");
    const int fr = (int)std::max(1.0, std::round(fps));
    const int frames = ((f[0].getIntValue() * 60 + f[1].getIntValue()) * 60 + f[2].getIntValue()) * fr + f[3].getIntValue();
    const int v = neg ? -frames : frames;
    if (v != reel->offsetFrames) { reel->offsetFrames = v; changed(); }
    showOffset();
}

// "Start at timecode": the clip's first frame at a timecode Bernd types (in the file's timecode)
void PictureView::askTimecode(int ci) {
    if (!reel || ci < 0 || ci >= (int)reel->clips.size()) return;
    const auto& c = reel->clips[(size_t)ci];
    auto* w = new juce::AlertWindow(T("Start at timecode"), TF("{1}: the timecode of its first frame (hh:mm:ss:ff)", c.file.getFileName()), juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor("tc", juce::String(formatTimecode(tc0 + c.at, fps)));
    w->addButton(T("Place"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton(T("Cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<PictureView> self(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([self, w, ci](int r) {
        if (!self || r != 1 || !self->reel || ci >= (int)self->reel->clips.size()) return;
        // hh:mm:ss:ff (also ; or . before the frames); fewer fields count from the right (ss:ff, mm:ss:ff)
        juce::StringArray f;
        f.addTokens(w->getTextEditorContents("tc").trim(), ":;.", "");
        f.removeEmptyStrings();
        if (f.isEmpty() || f.size() > 4) return;
        while (f.size() < 4) f.insert(0, "0");
        const double fr = std::max(1.0, std::round(self->fps));
        const double sec = f[0].getIntValue() * 3600.0 + f[1].getIntValue() * 60.0 + f[2].getIntValue() + f[3].getIntValue() / fr;
        auto& cl = self->reel->clips[(size_t)ci];
        cl.at = std::round((sec - self->tc0) * self->fps) / self->fps;   // whole frames
        cl.byTimecode = false;
        self->changed();
    }), true);
}

// ---------------------------------------------------------------------------------------------------------------------
PictureWindow::PictureWindow() : juce::DocumentWindow(T("MARK Picture"), pal().pn, closeButton | minimiseButton) {
    setUsingNativeTitleBar(true);
    pv = new PictureView();
    setContentOwned(pv, false);
    setResizable(true, false);
    setResizeLimits(780, 440, 4000, 3000);   // the button row needs 780 px (no overlaps)
    centreWithSize(960, 640);
}

} // namespace mark
