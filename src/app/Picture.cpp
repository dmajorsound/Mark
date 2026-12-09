#include "Picture.h"
#include "Lang.h"
#include "Theme.h"
#include <cmath>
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
        co->setProperty("track", c.track);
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
            rc.track = std::max(0, (int)c["track"]);   // older reviews: all on V1
            VideoReader rd; std::string err;
            if (rd.open(rc.file.getFullPathName().toStdString(), err)) rc.info = rd.info();
            else rc.error = rc.file.existsAsFile() ? juce::String(err) : juce::String("missing");
            r->clips.push_back(rc);
        }
    return r;
}

int topClipAt(const std::vector<ReelClip>& clips, double t) {
    int best = -1;
    for (int i = 0; i < (int)clips.size(); ++i) {
        const auto& c = clips[(size_t)i];
        if (!c.error.isEmpty() || t < c.at || t >= c.at + c.info.duration) continue;
        if (best < 0 || c.track >= clips[(size_t)best].track) best = i;   // higher track, or later on the same track
    }
    return best;
}

void Reel::compactTracks() {
    std::vector<int> used;
    for (auto& c : clips) if (std::find(used.begin(), used.end(), c.track) == used.end()) used.push_back(c.track);
    std::sort(used.begin(), used.end());
    for (auto& c : clips) c.track = (int)(std::find(used.begin(), used.end(), c.track) - used.begin());
}

void addClip(Reel& reel, const juce::File& f, double fileTcStart, double fileLength, int track) {
    // the same file again (re-exported, or found again after it was missing): it replaces the old entry
    reel.clips.erase(std::remove_if(reel.clips.begin(), reel.clips.end(), [&](const ReelClip& c) { return c.file == f; }), reel.clips.end());
    ReelClip c;
    c.file = f;
    c.track = std::max(0, track);
    VideoReader rd; std::string err;
    if (!rd.open(f.getFullPathName().toStdString(), err)) { c.error = err; reel.clips.push_back(c); return; }
    c.info = rd.info();
    const double byTc = c.info.tcStart - fileTcStart;
    // its timecode places it on (or close to) the file: use it. Else after the last clip.
    if (c.info.tcStart >= 0 && byTc > -c.info.duration && byTc < fileLength + 600.0) { c.at = byTc; c.byTimecode = true; }
    else { c.at = 0.0; for (auto& o : reel.clips) if (o.track == c.track) c.at = std::max(c.at, o.at + o.info.duration); }
    reel.clips.push_back(c);
    reel.compactTracks();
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
        const int idx = topClipAt(r.clips, t);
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
    // snap and zoom, in a row above the timeline
    snapLabel.setFont(uiFont(12.0f));
    snapLabel.setJustificationType(juce::Justification::centredRight);
    snapBox.addItem(T("Off"), 1);
    snapBox.addItem(T("Frames"), 2);
    snapBox.addItem(T("Seconds"), 3);
    snapBox.setSelectedId(2, juce::dontSendNotification);
    for (juce::Component* c : { (juce::Component*)&snapLabel, (juce::Component*)&snapBox })
        c->getProperties().set("hint", "Snap · moved clips snap to whole frames or whole seconds of the timecode, and to clip edges and the playhead"_u);
    snapBox.onChange = [this] { snap = snapBox.getSelectedId() - 1; if (onSnapChanged) onSnapChanged(snap); };
    zoomOut.getProperties().set("hint", "Zoom out the timeline · Cmd + scroll or pinch zooms at the mouse"_u);
    zoomIn.getProperties().set("hint", "Zoom in the timeline · Cmd + scroll or pinch zooms at the mouse"_u);
    zoomFit.getProperties().set("hint", "Show the whole timeline · or double-click the ruler"_u);
    zoomOut.onClick = [this] { zoomAround(1.5, getTime ? getTime() : viewStart + span() / 2); };
    zoomIn.onClick = [this] { zoomAround(1.0 / 1.5, getTime ? getTime() : viewStart + span() / 2); };
    zoomFit.onClick = [this] { viewSpan = 0.0; viewStart = 0.0; repaint(); };
    zoomOut.setConnectedEdges(juce::Button::ConnectedOnRight);
    zoomIn.setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    zoomFit.setConnectedEdges(juce::Button::ConnectedOnLeft);
    for (juce::Component* c : { (juce::Component*)&snapLabel, (juce::Component*)&snapBox, (juce::Component*)&zoomOut, (juce::Component*)&zoomIn, (juce::Component*)&zoomFit }) addAndMakeVisible(c);
    // decouple the picture from the audio: off for this file, or all clips away
    offBtn.setClickingTogglesState(true);
    offBtn.getProperties().set("hint", "Picture off for this file (audio-only submissions): nothing plays along. The clips stay; switch on again any time");
    offBtn.onClick = [this] { if (onPictureOffChanged) onPictureOffChanged(offBtn.getToggleState()); };
    clearBtn.getProperties().set("hint", "Remove all clips from this reel (the video files stay on the disk)");
    clearBtn.onClick = [this] {
        if (!reel || reel->clips.empty()) return;
        juce::Component::SafePointer<PictureView> self(this);
        juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon).withTitle(T("Remove all clips"))
                                         .withMessage(TF("Remove all {1} clips from the reel?", (int)reel->clips.size()))
                                         .withButton(T("Remove"), 1).withButton(T("Cancel"), 0).withAssociatedComponent(this),
                                     [self](int r) { if (self && r == 1 && self->reel) { self->reel->clips.clear(); self->frame = juce::Image(); self->changed(); } });
    };
    addAndMakeVisible(offBtn); addAndMakeVisible(clearBtn);
    minus.setConnectedEdges(juce::Button::ConnectedOnRight);
    plus.setConnectedEdges(juce::Button::ConnectedOnLeft);
    startTimerHz(50);
}

PictureView::~PictureView() { stopTimer(); server.reset(); }

void PictureView::setReel(std::shared_ptr<Reel> r, double fileLength, double tcStart, double f) {
    reel = std::move(r); length = fileLength; tc0 = tcStart; fps = f;
    frame = juce::Image(); frameClip.clear(); lastShown = -1.0;
    viewStart = 0.0; viewSpan = 0.0;
    resized();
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

void PictureView::setPictureOff(bool o) {
    off = o;
    offBtn.setToggleState(o, juce::dontSendNotification);
    if (o) frame = juce::Image();
    lastShown = -1.0;
    repaint();
}

void PictureView::setSnap(int mode) { snap = juce::jlimit(0, 2, mode); snapBox.setSelectedId(snap + 1, juce::dontSendNotification); }

// dropped on a track: onto that track; on the empty lane on top: a new track; anywhere else: V1
void PictureView::filesDropped(const juce::StringArray& files, int x, int y) {
    juce::ignoreUnused(x);
    addFiles(files, std::max(0, trackAtY(y)));
}

void PictureView::addFiles(const juce::StringArray& paths, int track) {
    if (!reel) return;
    juce::StringArray sorted(paths); sorted.sortNatural();
    // clips with a source timecode first (they know their place), then the others one after the other behind them
    juce::StringArray timed, untimed;
    for (auto& p : sorted) {
        VideoReader rd; std::string err;
        (rd.open(p.toStdString(), err) && rd.info().tcStart >= 0 ? timed : untimed).add(p);
    }
    for (auto& p : timed) addClip(*reel, juce::File(p), tc0, length, track);
    for (auto& p : untimed) addClip(*reel, juce::File(p), tc0, length, track);
    changed();
}

void PictureView::changed() {
    if (reel) reel->compactTracks();
    resized();   // the number of tracks sets the timeline's height
    lastShown = -1.0;
    if (onReelChanged) onReelChanged();
    repaint();
}

// ---- the timeline: [snap · zoom] row 28, ruler 18, the tracks (top track on top), an empty lane for a new track ----
static constexpr int kTlRow = 28, kRuler = 18, kNewLane = 16, kNames = 30;
int PictureView::laneH() const {
    const int n = reel ? reel->tracks() : 1;
    return n <= 4 ? 24 : std::max(14, 96 / n);   // up to four tracks full height, more share the room
}
int PictureView::timelineH() const { return kTlRow + kRuler + (reel ? reel->tracks() : 1) * laneH() + kNewLane + 8; }
juce::Rectangle<int> PictureView::pictureArea() const { return getLocalBounds().withTrimmedBottom(46 + timelineH()); }
juce::Rectangle<int> PictureView::timelineArea() const {
    return getLocalBounds().withTrimmedBottom(46).removeFromBottom(timelineH()).withTrimmedTop(kTlRow).reduced(10, 0).withTrimmedBottom(4);
}
juce::Rectangle<int> PictureView::rulerArea() const { return timelineArea().withTrimmedLeft(kNames).removeFromTop(kRuler); }
juce::Rectangle<int> PictureView::stripArea() const { return timelineArea().withTrimmedLeft(kNames); }
juce::Rectangle<int> PictureView::laneRect(int track) const {
    const auto s = stripArea().withTrimmedTop(kRuler);
    const int n = reel ? reel->tracks() : 1, h = laneH();
    if (track >= n) return s.withHeight(kNewLane);
    return { s.getX(), s.getY() + kNewLane + (n - 1 - track) * h, s.getWidth(), h };
}
int PictureView::trackAtY(int y) const {
    if (!reel) return -1;
    const int n = reel->tracks();
    for (int t = 0; t <= n; ++t) { const auto r = laneRect(t); if (y >= r.getY() && y < r.getBottom()) return t; }
    return -1;
}

double PictureView::fullSpan() const { return std::max({ length, reel ? reel->end() : 0.0, 1.0 }); }
void PictureView::clampView() {
    const double full = fullSpan();
    if (viewSpan > 0.0) viewSpan = juce::jlimit(std::max(0.2, 8.0 / std::max(1.0, fps)), full, viewSpan);   // down to ~8 frames
    if (viewSpan >= full) viewSpan = 0.0;
    viewStart = juce::jlimit(0.0, std::max(0.0, full - span()), viewStart);
}
// zoom by factor (< 1 = in) and keep time t where it is on the screen
void PictureView::zoomAround(double factor, double t) {
    const double s0 = span(), rel = juce::jlimit(0.0, 1.0, (t - viewStart) / s0);
    viewSpan = s0 * factor;
    viewStart = t - rel * std::min(viewSpan, fullSpan());
    clampView();
    repaint();
}

double PictureView::xToTimeFree(int x) const {
    const auto s = stripArea();
    return viewStart + (double)(x - s.getX()) / std::max(1, s.getWidth()) * span();
}
double PictureView::xToTime(int x) const { return juce::jlimit(0.0, fullSpan(), xToTimeFree(x)); }
int PictureView::timeToX(double t) const {
    const auto s = stripArea();
    return s.getX() + (int)std::lround((t - viewStart) / span() * s.getWidth());
}

int PictureView::clipUnder(juce::Point<int> p) const {
    if (!reel) return -1;
    const int tr = trackAtY(p.y);
    if (tr < 0 || p.x < stripArea().getX()) return -1;
    for (int i = (int)reel->clips.size() - 1; i >= 0; --i) {
        const auto& c = reel->clips[(size_t)i];
        if (c.track == tr && p.x >= timeToX(c.at) && p.x <= std::max(timeToX(c.at) + 3, timeToX(c.at + c.info.duration))) return i;
    }
    return -1;
}

// where a moved clip lands: on the grid (whole frames or whole seconds of the timecode), then pulled onto a clip edge,
// the playhead or the file start when one is within 8 px. guide: the edge it was pulled to (-1e9: none)
double PictureView::snapClip(int ci, double at, double& guide) const {
    guide = -1e9;   // none
    if (snap == 0 || !reel) return at;
    const double f = std::max(1.0, fps);
    at = snap == 1 ? std::round((tc0 + at) * f) / f - tc0 : std::round(tc0 + at) - tc0;
    const double len = reel->clips[(size_t)ci].info.duration;
    std::vector<double> edges { 0.0, length };
    if (getTime) edges.push_back(getTime());
    for (size_t i = 0; i < reel->clips.size(); ++i)
        if ((int)i != ci) { edges.push_back(reel->clips[i].at); edges.push_back(reel->clips[i].at + reel->clips[i].info.duration); }
    int best = 9; double to = at; bool found = false;
    for (double e : edges) {
        const int dStart = std::abs(timeToX(at) - timeToX(e)), dEnd = std::abs(timeToX(at + len) - timeToX(e));
        if (dStart < best) { best = dStart; to = e; guide = e; found = true; }
        if (dEnd < best) { best = dEnd; to = e - len; guide = e; found = true; }
    }
    return found ? to : at;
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
    if (!isShowing() || !getTime || !reel || off) return;   // picture off: nothing plays along
    const double t = getTime();
    if (std::abs(t - lastShown) < 1e-4) return;
    lastShown = t;
    // zoomed in: the view follows the playhead when it runs out of sight (not while a clip is moved)
    if (viewSpan > 0.0 && !dragging && !scrubbing && (t < viewStart || t > viewStart + viewSpan)) {
        viewStart = t - viewSpan * 0.1; clampView(); repaint();
    }
    request(t);
    repaint(timelineArea().expanded(2));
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
    // above the timeline: Snap [Frames] on the left, [- + Fit] zoom on the right
    auto tl = getLocalBounds().withTrimmedBottom(46).removeFromBottom(timelineH()).removeFromTop(kTlRow).reduced(10, 3).withTrimmedTop(2);
    const int lw = juce::GlyphArrangement::getStringWidthInt(uiFont(12.0f), snapLabel.getText()) + 10;
    snapLabel.setBounds(tl.removeFromLeft(lw));
    snapBox.setBounds(tl.removeFromLeft(118));
    const int fw = juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), zoomFit.getButtonText()) + 24;
    zoomFit.setBounds(tl.removeFromRight(std::max(48, fw)));
    zoomIn.setBounds(tl.removeFromRight(32));
    zoomOut.setBounds(tl.removeFromRight(32));
    // between them: Picture off, Remove all (only where they fit whole)
    tl.removeFromRight(16); tl.removeFromLeft(16);
    const int ow = juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), offBtn.getButtonText()) + 28;
    const int cw = juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), clearBtn.getButtonText()) + 28;
    offBtn.setVisible(tl.getWidth() >= ow);
    if (offBtn.isVisible()) offBtn.setBounds(tl.removeFromRight(ow));
    tl.removeFromRight(8);
    clearBtn.setVisible(tl.getWidth() >= cw);
    if (clearBtn.isVisible()) clearBtn.setBounds(tl.removeFromRight(cw));
    lastShown = -1.0;
}

void PictureView::paint(juce::Graphics& g) {
    const auto& p = pal();
    g.fillAll(p.pn);
    // ---- the picture ----
    auto pa = pictureArea();
    g.setColour(juce::Colours::black); g.fillRect(pa);
    const double t = frameTime >= 0 ? frameTime : (getTime ? getTime() : 0.0);
    if (off) {
        g.setFont(uiFont(13.0f)); g.setColour(juce::Colour(0xff8a8f98));
        g.drawFittedText(T("Picture off for this file: the audio plays without picture. Picture off again to switch it on."), pa.reduced(30), juce::Justification::centred, 3);
    } else if (frame.isValid()) {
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
    // ---- the timeline: ruler, the tracks (top track on top), an empty lane for a new track ----
    const auto tl = timelineArea();
    const auto s = stripArea();
    g.setColour(p.tb); g.fillRoundedRectangle(tl.toFloat(), 6.0f);
    g.setColour(p.ln); g.drawRoundedRectangle(tl.toFloat().reduced(0.5f), 6.0f, 1.0f);
    if (!reel) return;
    const double fr = std::max(1.0, std::round(fps));
    // ruler: timecode ticks, the step chosen so labels never touch
    {
        const auto ru = rulerArea();
        g.setColour(p.ln); g.fillRect(ru.getX(), ru.getBottom() - 1, ru.getWidth(), 1);
        const double pxPerSec = s.getWidth() / span();
        const double steps[] = { 1 / fr, 2 / fr, 5 / fr, 10 / fr, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600 };
        const int labelW = juce::GlyphArrangement::getStringWidthInt(monoFont(10.0f, false), "00:00:00:00") + 14;
        double step = 3600;
        for (double st : steps) if (st * pxPerSec >= labelW) { step = st; break; }
        // ticks on the timecode's grid (whole steps of the file's timecode), not of the file's first sample
        const double first = std::ceil((tc0 + viewStart) / step - 1e-9) * step - tc0;
        g.setFont(monoFont(10.0f, false));
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(ru);
        for (double t = first; t <= viewStart + span() + 1e-9; t += step) {
            const int x = timeToX(t);
            g.setColour(p.mu.withAlpha(0.7f)); g.fillRect(x, ru.getBottom() - 6, 1, 5);
            g.setColour(p.mu);
            g.drawText(juce::String(formatTimecode(tc0 + t, fps)), x + 3, ru.getY(), labelW, ru.getHeight() - 3, juce::Justification::centredLeft, false);
        }
        // frame ticks once a frame is wide enough to see
        if (pxPerSec / fr >= 6.0) {
            g.setColour(p.mu.withAlpha(0.35f));
            for (double t = std::ceil((tc0 + viewStart) * fr) / fr - tc0; t <= viewStart + span(); t += 1.0 / fr) g.fillRect(timeToX(t), ru.getBottom() - 3, 1, 2);
        }
    }
    const int n = reel->tracks();
    const int target = dragging ? dragTrack : -1;
    for (int tr = 0; tr <= n; ++tr) {
        const auto lr = laneRect(tr);
        const auto nameR = juce::Rectangle<int>(tl.getX(), lr.getY(), kNames, lr.getHeight());
        if (tr == n) {   // the empty lane on top: drop or drag a clip here for a new track
            g.setColour(target == n ? p.accent.withAlpha(0.18f) : p.ln.withAlpha(0.25f));
            g.fillRect(lr.reduced(0, 2));
            if (lr.getWidth() > 160) {
                g.setColour(p.mu); g.setFont(uiFont(10.5f));
                g.drawText(T("New track: drop or drag a clip here"), lr.reduced(8, 0), juce::Justification::centredLeft, true);
            }
            continue;
        }
        g.setColour(p.ln.withAlpha(0.6f)); g.fillRect(s.getX(), lr.getY(), s.getWidth(), 1);   // the line between tracks
        if (target == tr) { g.setColour(p.accent.withAlpha(0.10f)); g.fillRect(lr); }
        g.setColour(tr == n - 1 ? p.ink : p.mu);   // the top track (the one seen) in the ink colour
        g.setFont(monoFont(11.0f, false));
        g.drawText("V" + juce::String(tr + 1), nameR, juce::Justification::centred, false);
    }
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(s);
        for (size_t i = 0; i < reel->clips.size(); ++i) {
            const auto& c = reel->clips[i];
            const int tr = (dragging && (int)i == dragClip) ? dragTrack : c.track;
            const auto lr = laneRect(tr);
            const int x0 = timeToX(c.at), x1 = std::max(x0 + 3, timeToX(c.at + c.info.duration));
            auto cr = juce::Rectangle<int>(x0, lr.getY() + 3, x1 - x0, lr.getHeight() - 5);
            if (cr.getRight() < s.getX() || cr.getX() > s.getRight()) continue;
            const bool active = (int)i == hoverClip || (dragging && (int)i == dragClip);
            juce::Colour fill = !c.error.isEmpty() ? p.fail.withAlpha(0.35f) : (c.byTimecode ? p.accent.withAlpha(p.dark ? 0.55f : 0.45f) : p.btnHi);
            if (active && !c.locked) fill = fill.brighter(p.dark ? 0.25f : 0.0f).darker(p.dark ? 0.0f : 0.08f);
            g.setColour(fill); g.fillRoundedRectangle(cr.toFloat(), 4.0f);
            g.setColour(active && !c.locked ? p.ink : (c.byTimecode ? p.accent : p.ln));
            g.drawRoundedRectangle(cr.toFloat().reduced(0.5f), 4.0f, active && !c.locked ? 1.6f : 1.0f);
            auto textArea = cr.getIntersection(s).reduced(6, 0);
            if (c.locked && textArea.getWidth() > 22) {   // a small padlock at the right end
                auto lk = textArea.removeFromRight(12).withSizeKeepingCentre(10, 12).toFloat();
                g.setColour(p.ink);
                g.drawRoundedRectangle(lk.withTrimmedTop(5.0f), 1.5f, 1.2f);
                juce::Path shackle; shackle.addCentredArc(lk.getCentreX(), lk.getY() + 5.0f, 3.0f, 3.5f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
                g.strokePath(shackle, juce::PathStrokeType(1.2f));
                textArea.removeFromRight(4);
            }
            if (textArea.getWidth() > 30 && cr.getHeight() >= 12) {
                g.setColour(p.ink); g.setFont(uiFont(cr.getHeight() >= 16 ? 11.0f : 9.5f));
                g.drawText(c.file.getFileNameWithoutExtension(), textArea, juce::Justification::centredLeft, true);
            }
        }
        // while a clip is moved: the edge it snapped to, and its new start as timecode
        if (dragging && dragClip >= 0 && dragClip < (int)reel->clips.size()) {
            if (guideAt >= -1e8) { g.setColour(p.accent); g.fillRect(timeToX(guideAt), s.getY(), 1, s.getHeight()); }
            const auto& c = reel->clips[(size_t)dragClip];
            const juce::String tc(formatTimecode(tc0 + c.at, fps));
            g.setFont(monoFont(11.0f));
            const int w = juce::GlyphArrangement::getStringWidthInt(monoFont(11.0f), tc) + 12;
            const auto ru = rulerArea();
            auto br = juce::Rectangle<int>(juce::jlimit(s.getX(), s.getRight() - w, timeToX(c.at)), ru.getY() + 1, w, ru.getHeight() - 2);
            g.setColour(p.ink); g.fillRoundedRectangle(br.toFloat(), 4.0f);
            g.setColour(p.pn); g.drawText(tc, br, juce::Justification::centred, false);
        }
        const double tt = getTime ? getTime() : 0.0;
        const int px = timeToX(tt);
        g.setColour(p.mint); g.fillRect(px - 1, s.getY(), 2, s.getHeight());
        // the master's length as a thin line under the tracks
        g.setColour(p.mu.withAlpha(0.5f));
        g.fillRect(timeToX(0), s.getBottom() - 3, timeToX(length) - timeToX(0), 2);
    }
}

// Zones: the ruler and the empty parts of the tracks move the playhead (click or drag); a clip is moved only by
// grabbing the clip itself (open hand). A click on a clip without moving it also just sets the playhead.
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
        m.addItem(6, T("One track up"), !c.locked);
        m.addItem(7, T("One track down"), !c.locked && c.track > 0);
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
            else if (cmd == 6) ++c.track;
            else if (cmd == 7) c.track = std::max(0, c.track - 1);
            else if (cmd == 4) { self->askTimecode(ci); return; }
            else return;
            self->changed();
        });
        return;
    }
    dragging = false; guideAt = -1e9;
    if (ci >= 0 && !reel->clips[(size_t)ci].locked && !e.mods.isShiftDown()) {
        dragClip = ci; dragTrack = reel->clips[(size_t)ci].track;
        dragFrom = xToTimeFree(pt.x); dragAt0 = reel->clips[(size_t)ci].at;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }
    if (stripArea().contains(pt)) { scrubbing = true; if (onSeek) onSeek(xToTime(pt.x)); }
}

void PictureView::mouseDrag(const juce::MouseEvent& e) {
    if (!reel) return;
    if (dragClip >= 0 && dragClip < (int)reel->clips.size()) {
        if (!dragging && e.getDistanceFromDragStart() < 4) return;   // a click, not a move yet
        dragging = true;
        auto& c = reel->clips[(size_t)dragClip];
        const double at = snapClip(dragClip, dragAt0 + xToTimeFree(e.getPosition().x) - dragFrom, guideAt);
        c.at = at; c.byTimecode = false;
        // up or down onto another track, or the empty lane on top for a new one
        const int tr = trackAtY(e.getPosition().y);
        if (tr >= 0) dragTrack = tr;
        else if (e.getPosition().y < laneRect(reel->tracks()).getY()) dragTrack = reel->tracks();
        else if (e.getPosition().y >= laneRect(0).getBottom()) dragTrack = 0;
        repaint();
        lastShown = -1.0;
    } else if (scrubbing && onSeek) onSeek(xToTime(e.getPosition().x));
}

void PictureView::mouseUp(const juce::MouseEvent& e) {
    if (dragClip >= 0) {
        if (!dragging) { if (onSeek) onSeek(xToTime(e.getPosition().x)); }
        else if (dragClip < (int)reel->clips.size()) { reel->clips[(size_t)dragClip].track = dragTrack; changed(); }
    }
    dragClip = -1; dragTrack = -1; dragging = false; scrubbing = false; guideAt = -1e9;
    mouseMove(e);
    repaint();
}

// the pointer says what a press will do: an open hand over a clip that can be moved, else the normal arrow
void PictureView::mouseMove(const juce::MouseEvent& e) {
    const int ci = clipUnder(e.getPosition());
    const bool movable = reel && ci >= 0 && !reel->clips[(size_t)ci].locked;
    if (ci != hoverClip) { hoverClip = ci; repaint(timelineArea()); }
    setMouseCursor(movable ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    const auto pt = e.getPosition();
    juce::String hint;
    if (movable) hint = N("Clip · drag to move it, up or down onto another track. It snaps to the grid, clip edges and the playhead. Click: playhead here. Right-click: more");
    else if (reel && ci >= 0) hint = N("Locked clip · right-click to unlock. Click: playhead here");
    else if (rulerArea().contains(pt)) hint = N("Timecode ruler · click or drag to move the playhead. Cmd + scroll or pinch zooms, scroll moves the view, double-click shows everything");
    else if (reel && trackAtY(pt.y) == reel->tracks()) hint = N("New track · drop video clips or drag a clip here to put it on a new track on top");
    else if (stripArea().contains(pt)) hint = N("Video tracks · the top track is the one you see; where it has a gap, the track below shows through. Click: playhead here");
    getProperties().set("hint", hint);
}
void PictureView::mouseExit(const juce::MouseEvent&) { if (hoverClip >= 0) { hoverClip = -1; repaint(timelineArea()); } }

void PictureView::mouseDoubleClick(const juce::MouseEvent& e) {
    if (rulerArea().contains(e.getPosition())) { viewSpan = 0.0; viewStart = 0.0; repaint(); }
}

// Cmd + scroll: zoom at the mouse; scroll (either direction) while zoomed in: move the view
void PictureView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (!reel || !timelineArea().contains(e.getPosition())) return;
    if (e.mods.isCommandDown() || e.mods.isCtrlDown()) { zoomAround(std::pow(0.8, w.deltaY * 4.0), xToTimeFree(e.getPosition().x)); return; }
    if (viewSpan <= 0.0) return;
    const float d = std::abs(w.deltaX) > std::abs(w.deltaY) ? -w.deltaX : -w.deltaY;
    viewStart += d * span() * 0.5;
    clampView(); repaint();
}
void PictureView::mouseMagnify(const juce::MouseEvent& e, float scale) {
    if (reel && timelineArea().contains(e.getPosition()) && scale > 0.0f) zoomAround(1.0 / scale, xToTimeFree(e.getPosition().x));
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
    setResizeLimits(780, 520, 4000, 3000);   // the button row needs 780 px; the timeline up to ~240 px (no overlaps)
    centreWithSize(960, 700);
}

} // namespace mark
