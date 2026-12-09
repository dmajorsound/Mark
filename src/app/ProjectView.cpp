#include "ProjectView.h"
#include "Lang.h"
#include <cmath>
#include <mutex>

namespace mark {

static constexpr int kHeader = 32, kStatus = 24;

// the waveforms of the session's media files (found next to the project), shared with the loader thread
struct ProjectView::Peaks {
    std::mutex lock;
    std::map<std::string, std::shared_ptr<const FilePeaks>> byName;   // lower-case file name -> peaks
    static constexpr double rate = 100.0;                                       // peaks per second
};

static std::string lowerName(const std::string& path) {
    const size_t s = path.find_last_of("/\\");
    std::string n = s == std::string::npos ? path : path.substr(s + 1);
    for (auto& c : n) c = (char)std::tolower((unsigned char)c);
    return n;
}

static juce::Colour rppColour(uint32_t c, juce::Colour fallback) {
    const auto rgb = rppColourToRgb(c);
    return rgb < 0 ? fallback : juce::Colour((juce::uint32)(0xff000000u | (uint32_t)rgb));
}

static juce::String dbText(double gain) {
    const double a = std::abs(gain);
    if (a < 1e-6) return "-inf dB";   // i18n: no
    const double db = 20.0 * std::log10(a);
    return (db >= 0 ? "+" : "") + juce::String(db, 1) + " dB";   // i18n: no
}

// REAPER-like height of a volume envelope value (amplitude, 1 = 0 dB, 2 = +6 dB)
static float volY(double amp) { return (float)std::pow(juce::jlimit(0.0, 1.0, amp / 2.0), 0.25); }

ProjectView::ProjectView() {
    peaks = std::make_shared<Peaks>();
    minusFr.setButtonText(T("-1 fr")); plusFr.setButtonText(T("+1 fr"));
    minusS.setButtonText(T("-1 s")); plusS.setButtonText(T("+1 s"));
    autoBtn.setButtonText(T("Auto"));
    volAll.setButtonText(T("Volume")); panAll.setButtonText(T("Pan"));
    closeBtn.setButtonText(juce::String::fromUTF8("\xc3\x97"));   // i18n: no (the close sign)
    minusFr.getProperties().set("hint", "Project one frame earlier against the file");
    plusFr.getProperties().set("hint", "Project one frame later against the file");
    minusS.getProperties().set("hint", "Project one second earlier against the file");
    plusS.getProperties().set("hint", "Project one second later against the file");
    autoBtn.getProperties().set("hint", "No correction: the file starts at its region, the render range or the project start (see Start)");
    startBtn.getProperties().set("hint", "Where this file starts in the project: its region (one file per region), the render range or the project start");
    volAll.getProperties().set("hint", "Volume envelopes of all tracks and items on / off · V: the selected track's"_u);
    panAll.getProperties().set("hint", "Pan envelopes of all tracks and items on / off · P: the selected track's"_u);
    closeBtn.getProperties().set("hint", "Take the REAPER project off this file");
    minusFr.onClick = [this] { nudge(-1); };
    plusFr.onClick = [this] { nudge(1); };
    minusS.onClick = [this] { nudge(-(int)std::max(1.0, std::round(fps))); };
    plusS.onClick = [this] { nudge((int)std::max(1.0, std::round(fps))); };
    autoBtn.onClick = [this] { if (item) { item->rppFrames = 0; if (onChanged) onChanged(); repaint(); } };
    startBtn.onClick = [this] { startMenu(); };
    volAll.onClick = [this] { toggleAll(false); };
    panAll.onClick = [this] { toggleAll(true); };
    closeBtn.onClick = [this] { if (onClose) onClose(); };
    minusFr.setConnectedEdges(juce::Button::ConnectedOnRight); plusFr.setConnectedEdges(juce::Button::ConnectedOnLeft);
    minusS.setConnectedEdges(juce::Button::ConnectedOnRight); plusS.setConnectedEdges(juce::Button::ConnectedOnLeft);
    volAll.setConnectedEdges(juce::Button::ConnectedOnRight); panAll.setConnectedEdges(juce::Button::ConnectedOnLeft);
    // vertical zoom of the tracks (also Alt + mouse wheel; double-click a track header: that track tall)
    flatterBtn.setButtonText("-"); tallerBtn.setButtonText("+");   // i18n: no
    flatterBtn.setConnectedEdges(juce::Button::ConnectedOnRight); tallerBtn.setConnectedEdges(juce::Button::ConnectedOnLeft);
    flatterBtn.getProperties().set("hint", T("Tracks flatter (Alt + mouse wheel)"));
    tallerBtn.getProperties().set("hint", T("Tracks taller, to see the waveforms and envelopes in detail (Alt + mouse wheel; double-click a track header: only that track)"));
    flatterBtn.onClick = [this] { zoomTracks(-1); };
    tallerBtn.onClick = [this] { zoomTracks(1); };
    // media not found next to the project: point MARK to the folder
    mediaBtn.getProperties().set("hint", T("The project's audio files were not found next to it: choose the folder they are in"));
    mediaBtn.onClick = [this] {
        auto fc = std::make_shared<juce::FileChooser>(T("Folder with the project's audio files"), item ? item->rppFile.getParentDirectory() : juce::File());
        juce::Component::SafePointer<ProjectView> self(this);
        fc->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [self, fc](const juce::FileChooser& c) {
            if (!self || !c.getResult().isDirectory()) return;
            self->mediaDir = c.getResult();
            self->peaksFor_ = juce::File();
            self->loadPeaks();
            self->repaint();
        });
    };
    for (auto* b : { &minusFr, &plusFr, &minusS, &plusS, &autoBtn, &startBtn, &volAll, &panAll, &closeBtn, &flatterBtn, &tallerBtn }) { b->setWantsKeyboardFocus(false); addAndMakeVisible(*b); }
    addChildComponent(vbar); vbar.addListener(this); vbar.setAutoHide(false); vbar.setSingleStepSize(24.0);   // the tracks taller than the view: scroll
    mediaBtn.setWantsKeyboardFocus(false);
    addChildComponent(mediaBtn);
    startTimerHz(30);
}

ProjectView::~ProjectView() { loader.removeAllJobs(true, 2000); }

void ProjectView::setItem(Item* it, double f) {
    if (it != item) scrollY = 0;
    const bool newProject = !it || !item || it->rppFile != item->rppFile;
    item = it; fps = f;
    if (newProject) {
        selTrack = -1; showVol.clear(); showPan.clear(); tall.clear(); mediaDir = juce::File();
        volAll.setToggleState(false, juce::dontSendNotification); panAll.setToggleState(false, juce::dontSendNotification);
        // the envelopes the student had visible in REAPER show at once (V / P still switch them)
        if (item && item->rpp)
            for (int i = 0; i < (int)item->rpp->tracks.size(); ++i) {
                const auto& t = item->rpp->tracks[(size_t)i];
                if (!t.volEnv.empty() && t.volEnv.visible) showVol.insert(i);
                if (!t.panEnv.empty() && t.panEnv.visible) showPan.insert(i);
            }
    }
    if (item && item->rpp && item->rppFile != peaksFor_) loadPeaks();
    resized();
    repaint();
}

// all volume (or pan) envelopes on, or all off again
void ProjectView::toggleAll(bool pan) {
    if (!item || !item->rpp) return;
    auto& shown = pan ? showPan : showVol;
    const bool anyOff = (int)shown.size() < (int)item->rpp->tracks.size();
    shown.clear();
    if (anyOff) for (int i = 0; i < (int)item->rpp->tracks.size(); ++i) shown.insert(i);
    (pan ? panAll : volAll).setToggleState(anyOff, juce::dontSendNotification);
    repaint();
}

double ProjectView::offsetSeconds() const {
    if (!item || !item->rpp) return 0.0;
    return item->rppStartSeconds() + item->rppFrames / std::max(1.0, fps);
}

void ProjectView::nudge(int frames) {
    if (!item) return;
    item->rppFrames += frames;
    if (onChanged) onChanged();
    repaint();
}

// where the file starts in the project
void ProjectView::startMenu() {
    if (!item || !item->rpp) return;
    const auto& pr = *item->rpp;
    juce::PopupMenu m;
    const int auto_ = pr.regionForFile(item->file.getFileName().toStdString());
    m.addItem(1, TF("Auto ({1})", auto_ >= 0 ? TF("region {1}", juce::String::fromUTF8(pr.markers[(size_t)auto_].name.c_str())) : T(juce::String(pr.renderSource))), true, item->rppStart == -2);
    m.addItem(2, TF("Render range ({1})", T(juce::String(pr.renderSource))), true, item->rppStart == -1);
    m.addItem(3, T("Project start (0)"), true, item->rppStart == -3);
    juce::PopupMenu regions;
    for (size_t i = 0; i < pr.markers.size(); ++i)
        if (pr.markers[i].end >= 0)
            regions.addItem(100 + (int)i, juce::String::fromUTF8(pr.markers[i].name.c_str()).isNotEmpty() ? juce::String::fromUTF8(pr.markers[i].name.c_str()) : TF("Region {1}", (int)i + 1),
                            true, item->rppStart == (int)i);
    if (regions.getNumItems() > 0) m.addSubMenu(T("Region"), regions);
    juce::Component::SafePointer<ProjectView> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&startBtn), [self](int r) {
        if (!self || !self->item || r == 0) return;
        self->item->rppStart = r == 1 ? -2 : r == 2 ? -1 : r == 3 ? -3 : r - 100;
        self->item->rppFrames = 0;
        if (self->onChanged) self->onChanged();
        self->resized(); self->repaint();
    });
}

// ---- waveforms: the media files of the session, found next to the project or in the submission's folder ----
void ProjectView::loadPeaks() {
    peaksFor_ = item->rppFile;
    peaks = std::make_shared<Peaks>();
    std::set<std::string> wanted;
    for (const auto& t : item->rpp->tracks) for (const auto& i : t.items) if (!i.sourceFile.empty()) wanted.insert(lowerName(i.sourceFile));
    mediaWanted = (int)wanted.size(); mediaFound = 0;
    if (wanted.empty()) return;
    auto p = peaks;
    const juce::File dir = item->rppFile.getParentDirectory(), fileDir = item->file.getParentDirectory(), extra = mediaDir;
    juce::Component::SafePointer<ProjectView> self(this);
    loader.addJob([p, wanted, dir, fileDir, extra, self] {
        // the files with those names: in the folder the user chose, the project's folder (and its sub folders),
        // then the submission's folder
        std::map<std::string, juce::File> found;
        for (const auto& d : { extra, dir, fileDir }) {
            if (!d.isDirectory()) continue;
            int n = 0;
            for (const auto& e : juce::RangedDirectoryIterator(d, true, "*", juce::File::findFiles)) {
                if (++n > 5000) break;
                const auto name = lowerName(e.getFile().getFileName().toStdString());
                if (wanted.count(name) && !found.count(name)) found[name] = e.getFile();
            }
        }
        const int nFound = (int)found.size();
        juce::MessageManager::callAsync([self, nFound] { if (self) { self->mediaFound = nFound; self->resized(); self->repaint(); } });
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        for (const auto& [name, f] : found) {
            std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f));
            if (!rd || rd->sampleRate <= 0 || rd->lengthInSamples <= 0) continue;
            const int step = std::max(1, (int)std::lround(rd->sampleRate / Peaks::rate));
            const juce::int64 len = std::min<juce::int64>(rd->lengthInSamples, (juce::int64)(rd->sampleRate * 3600.0));
            // one peak line per channel (up to 16), and the mono downmix (for items set to "mono (mix)")
            const int nch = juce::jlimit(1, 16, (int)rd->numChannels);
            auto v = std::make_shared<FilePeaks>();
            v->ch.resize((size_t)nch);
            for (auto& c : v->ch) c.reserve((size_t)(len / step + 1));
            v->mix.reserve((size_t)(len / step + 1));
            juce::AudioBuffer<float> buf((int)rd->numChannels, step * 512);
            for (juce::int64 pos = 0; pos < len; pos += step * 512) {
                const int n = (int)std::min<juce::int64>(step * 512, len - pos);
                rd->read(&buf, 0, n, pos, true, true);
                for (int s = 0; s < n; s += step) {
                    const int e = std::min(n, s + step);
                    for (int c = 0; c < nch; ++c) v->ch[(size_t)c].push_back(buf.getMagnitude(c, s, e - s));
                    float mx = 0.0f;
                    for (int k = s; k < e; ++k) {
                        float sum = 0.0f;
                        for (int c = 0; c < nch; ++c) sum += buf.getSample(c, k);
                        mx = std::max(mx, std::abs(sum / (float)nch));
                    }
                    v->mix.push_back(mx);
                }
            }
            { std::lock_guard<std::mutex> g(p->lock); p->byName[name] = v; }
            juce::MessageManager::callAsync([self] { if (self) self->repaint(); });
        }
    });
}

// the peak lines an item plays, by the take's channel mode (CHANMODE)
std::vector<const std::vector<float>*> ProjectView::itemChannels(const FilePeaks& pk, int mode) {
    const int n = (int)pk.ch.size();
    if (mode == 2 || n == 1) return { &pk.mix };                                  // mono downmix (or a mono file)
    if (mode == 3) return { &pk.ch[0] };                                          // mono: left
    if (mode == 4) return { &pk.ch[(size_t)std::min(1, n - 1)] };                 // mono: right
    if (mode >= 5 && mode - 3 < n && mode < 67) return { &pk.ch[(size_t)(mode - 3)] };   // mono of one channel
    std::vector<const std::vector<float>*> v;
    for (const auto& c : pk.ch) v.push_back(&c);
    if (mode == 1 && n >= 2) std::swap(v[0], v[1]);                               // stereo reversed
    return v;
}

// how the item plays its channels, for the hover text
juce::String ProjectView::channelText(const FilePeaks* pk, int mode) {
    if (mode == 1) return T("stereo, reversed");
    if (mode == 2) return T("mono (downmix)");
    if (mode == 3) return T("mono (left)");
    if (mode == 4) return T("mono (right)");
    if (mode >= 5 && mode < 67) return TF("mono (channel {1})", mode - 2);
    if (!pk) return {};
    const int n = (int)pk->ch.size();
    return n == 1 ? T("mono") : n == 2 ? T("stereo") : TF("{1} channels", n);
}

const ProjectView::FilePeaks* ProjectView::peaksFor(const std::string& source) const {
    std::lock_guard<std::mutex> g(peaks->lock);
    auto it = peaks->byName.find(lowerName(source));
    return it == peaks->byName.end() ? nullptr : it->second.get();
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
// REAPER's default track height (TRACKHEIGHT 0) in its default theme, about
static constexpr int kReaperDefaultH = 60;
int ProjectView::heightOf(int t) const {
    if (!item || !item->rpp || t < 0 || t >= (int)item->rpp->tracks.size()) return 0;
    const auto& tr = item->rpp->tracks[(size_t)t];
    if (tr.hidden) return 0;   // as in REAPER: hidden, or in a collapsed folder
    const int base = tr.height > 0 ? tr.height : kReaperDefaultH;
    return std::max(14, (int)std::lround(base * trackScale * (tall.count(t) ? 3.0 : 1.0)));
}
int ProjectView::contentHeight() const {
    int h = 0;
    if (item && item->rpp) for (int t = 0; t < (int)item->rpp->tracks.size(); ++t) h += heightOf(t);
    return h;
}
// a track's lane (empty when hidden); it may reach out of the view when scrolled, the drawing is clipped to it
juce::Rectangle<int> ProjectView::laneRect(int t) const {
    const int h = heightOf(t);
    if (h <= 0) return {};
    const auto la = lanesArea();
    int y = la.getY() - scrollY;
    for (int k = 0; k < t; ++k) y += heightOf(k);
    const juce::Rectangle<int> r(la.getX(), y, la.getWidth() - (vbar.isVisible() ? vbar.getWidth() : 0), h);
    return r.intersects(la) ? r : juce::Rectangle<int>();
}
int ProjectView::trackAt(int y) const {
    if (!item || !item->rpp) return -1;
    for (int t = 0; t < (int)item->rpp->tracks.size(); ++t) {
        const auto r = laneRect(t);
        if (!r.isEmpty() && y >= r.getY() && y < r.getBottom()) return t;
    }
    return -1;
}
void ProjectView::zoomTracks(int steps) {
    // steps of a quarter; the track under the middle of the view stays where it is
    const auto la = lanesArea();
    const double before = (double)(scrollY + la.getHeight() / 2) / std::max(1, contentHeight());
    for (int i = 0; i < std::abs(steps); ++i) trackScale = steps > 0 ? trackScale * 1.25 : trackScale / 1.25;
    trackScale = juce::jlimit(0.25, 8.0, trackScale);
    scrollY = (int)std::lround(before * contentHeight()) - la.getHeight() / 2;
    updateScrollBar();
    repaint();
}
void ProjectView::updateScrollBar() {
    const auto la = lanesArea();
    const int total = contentHeight();
    scrollY = juce::jlimit(0, std::max(0, total - la.getHeight()), scrollY);
    vbar.setBounds(la.getRight() - 10, la.getY(), 10, la.getHeight());
    vbar.setRangeLimits(0.0, (double)std::max(total, la.getHeight()), juce::dontSendNotification);
    vbar.setCurrentRange((double)scrollY, (double)la.getHeight(), juce::dontSendNotification);
    vbar.setVisible(total > la.getHeight());
}
void ProjectView::scrollBarMoved(juce::ScrollBar*, double start) { scrollY = (int)std::lround(start); repaint(); }
juce::Rectangle<int> ProjectView::headerRect(int t) const {
    const auto ax = getTimeAxis ? getTimeAxis() : juce::Range<float>(160.0f, (float)getWidth());
    const auto l = laneRect(t);
    return l.isEmpty() ? l : l.withWidth((int)ax.getStart() - 6 - l.getX()).withTrimmedLeft(6).reduced(0, 1);
}
juce::Rectangle<int> ProjectView::envButton(int t, bool pan) const {
    auto h = headerRect(t);
    if (h.isEmpty()) return h;
    h = h.withTrimmedRight(4);
    auto p = h.removeFromRight(18);
    auto v = h.removeFromRight(20);
    return (pan ? p : v).withSizeKeepingCentre(16, 16);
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
    auto h = getLocalBounds().removeFromTop(kHeader).reduced(10, 4).withTrimmedRight(toolsInset);
    closeBtn.setBounds(h.removeFromRight(26)); h.removeFromRight(10);
    const int aw = juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), autoBtn.getButtonText()) + 24;
    autoBtn.setBounds(h.removeFromRight(aw)); h.removeFromRight(8);
    plusS.setBounds(h.removeFromRight(48)); minusS.setBounds(h.removeFromRight(48)); h.removeFromRight(6);
    plusFr.setBounds(h.removeFromRight(52)); minusFr.setBounds(h.removeFromRight(52)); h.removeFromRight(12);
    startBtn.setButtonText(item && item->rpp ? TF("Start: {1}", item->rppStartName()) : T("Start"));
    const int sw = std::min(240, juce::GlyphArrangement::getStringWidthInt(uiFont(13.0f), startBtn.getButtonText()) + 26);
    startBtn.setBounds(h.removeFromRight(sw)); h.removeFromRight(12);
    // Volume / Pan (all envelopes) on the right of the status row
    auto st = getLocalBounds().withTrimmedTop(kHeader).removeFromTop(kStatus + 2).reduced(10, 0);
    const int pw = juce::GlyphArrangement::getStringWidthInt(uiFont(12.0f), panAll.getButtonText()) + 20;
    const int vw = juce::GlyphArrangement::getStringWidthInt(uiFont(12.0f), volAll.getButtonText()) + 20;
    panAll.setBounds(st.removeFromRight(pw)); volAll.setBounds(st.removeFromRight(vw));
    st.removeFromRight(10);
    tallerBtn.setBounds(st.removeFromRight(30)); flatterBtn.setBounds(st.removeFromRight(30));
    st.removeFromRight(10);
    const juce::String mt = TF("Media {1} of {2} found - find ...", mediaFound, mediaWanted);
    mediaBtn.setButtonText(mt);
    const int mw = juce::GlyphArrangement::getStringWidthInt(uiFont(12.0f), mt) + 22;
    mediaBtn.setVisible(item && item->rpp && mediaWanted > 0 && mediaFound < mediaWanted && st.getWidth() > mw + 260);
    mediaBtn.setBounds(st.removeFromRight(mw));
    updateScrollBar();
}

// ---- drawing ----

void ProjectView::drawEnvelope(juce::Graphics& g, const RppEnvelope& e, bool pan, double base, juce::Rectangle<float> r,
                               double off, juce::Range<float> ax, juce::Colour c) const {
    if (e.points.empty()) return;
    auto yOf = [&](double v) {
        const float n = pan ? (float)(0.5 - 0.5 * juce::jlimit(-1.0, 1.0, v)) : 1.0f - volY(v);   // pan: one side at the top
        return r.getY() + 2.0f + n * (r.getHeight() - 4.0f);
    };
    juce::Path path;
    const float x0 = std::max(ax.getStart(), r.getX()), x1 = std::min(ax.getEnd(), r.getRight());
    bool started = false;
    // pixel by pixel; between two points the first point's shape decides
    for (float x = x0; x <= x1; x += 2.0f) {
        const double t = fileOfX(x) + off - base;
        double v = e.points.front().value;
        if (t >= e.points.back().time) v = e.points.back().value;
        else if (t > e.points.front().time) {
            size_t i = 1;
            while (i < e.points.size() && e.points[i].time < t) ++i;
            const auto& a = e.points[i - 1]; const auto& b = e.points[i];
            const double u = b.time > a.time ? (t - a.time) / (b.time - a.time) : 1.0;
            const double w = a.shape == 1 ? 0.0 : a.shape == 2 ? 0.5 - 0.5 * std::cos(u * 3.14159265358979)
                           : a.shape == 3 ? 1.0 - (1.0 - u) * (1.0 - u) : a.shape == 4 ? u * u : u;
            v = a.value + (b.value - a.value) * w;
        }
        const float y = yOf(v);
        if (!started) { path.startNewSubPath(x, y); started = true; } else path.lineTo(x, y);
    }
    g.setColour(c.withAlpha(e.active ? 0.95f : 0.45f));
    g.strokePath(path, juce::PathStrokeType(1.6f));
    for (const auto& pt : e.points) {   // the points themselves
        const float x = xOfFile(pt.time + base - off);
        if (x < x0 - 2 || x > x1 + 2) continue;
        g.fillEllipse(x - 2.5f, yOf(pt.value) - 2.5f, 5.0f, 5.0f);
    }
}

void ProjectView::drawItem(juce::Graphics& g, const RppTrack& tr, const RppItem& it, juce::Rectangle<float> r, double off, double proj, juce::Range<float> ax) const {
    const auto& p = pal();
    const bool playing = !it.muted && !tr.muted && proj >= it.position && proj < it.position + it.length;
    const juce::Colour base = rppColour(it.colour, rppColour(tr.colour, juce::Colour(0xff6f7b88)));
    const bool dim = it.muted || tr.muted;
    auto clip = r.getIntersection(juce::Rectangle<float>(ax.getStart(), r.getY(), ax.getLength(), r.getHeight()));
    if (clip.isEmpty()) return;
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(clip.getSmallestIntegerContainer());
    // the body: solid in its colour as in REAPER, a little brighter when it plays now, faint when muted
    const juce::Colour body = dim ? base.withMultipliedSaturation(0.3f).withAlpha(0.35f) : playing ? base.brighter(0.18f) : base;
    g.setColour(body);
    g.fillRoundedRectangle(r, 3.0f);
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.drawRoundedRectangle(r.reduced(0.5f), 3.0f, 1.0f);
    // the waveform (when the media file is there), with the gain and the fades; dark on light items, light on dark
    const juce::Colour waveC = base.getPerceivedBrightness() > 0.55f ? juce::Colours::black.withAlpha(0.72f) : juce::Colours::white.withAlpha(0.82f);
    if (const auto* pk = peaksFor(it.sourceFile); pk && !pk->mix.empty() && r.getHeight() > 10.0f) {
        // the channels the item plays, each in its own lane as in REAPER (stereo: L above R);
        // on tall tracks under a strip for the name, so the name stays readable
        const auto wr = r.getHeight() >= 40.0f ? r.withTrimmedTop(15.0f) : r;
        const auto lanes = itemChannels(*pk, it.chanMode);
        const int n = (int)lanes.size();
        // one lane per channel, as in REAPER (only when a lane would be under 2 px: one lane for all)
        const bool split = n > 1 && wr.getHeight() / (float)n >= 2.0f;
        const int shownLanes = split ? n : 1;
        const float laneHgt = wr.getHeight() / (float)shownLanes;
        g.setColour(dim ? waveC.withMultipliedAlpha(0.4f) : waveC);
        for (int l = 0; l < shownLanes; ++l) {
            const float mid = wr.getY() + laneHgt * ((float)l + 0.5f), half = laneHgt * 0.45f;
            for (float x = clip.getX(); x < clip.getRight(); x += 1.0f) {
                const double local = fileOfX(x) + off - it.position;
                if (local < 0 || local > it.length) continue;
                const double src = it.sourceOffset + local * it.playRate;
                const auto idx = (size_t)std::max(0.0, src * Peaks::rate);
                float pkv = 0.0f;
                if (split) { if (idx < lanes[(size_t)l]->size()) pkv = (*lanes[(size_t)l])[idx]; else continue; }
                else { bool any = false; for (auto* ln : lanes) if (idx < ln->size()) { pkv = std::max(pkv, (*ln)[idx]); any = true; } if (!any) continue; }
                double a = pkv * std::abs(it.gain);
                if (it.fadeIn.length > 0 && local < it.fadeIn.length) a *= rppFadeGain(it.fadeIn, local / it.fadeIn.length);
                if (it.fadeOut.length > 0 && local > it.length - it.fadeOut.length) a *= rppFadeGain(it.fadeOut, (it.length - local) / it.fadeOut.length);
                const float hgt = (float)std::min(1.0, a) * half;
                g.fillRect(x, mid - hgt, 1.0f, std::max(1.0f, hgt * 2.0f));
            }
            if (l > 0) {   // a thin line between the channels
                g.setColour(juce::Colours::black.withAlpha(0.25f));
                g.fillRect(wr.getX() + 1.0f, wr.getY() + laneHgt * (float)l, wr.getWidth() - 2.0f, 1.0f);
                g.setColour(dim ? waveC.withMultipliedAlpha(0.4f) : waveC);
            }
        }
    }
    // fades: the part above the curve darker, the curve as a line (two overlapping items show their crossfade)
    auto fade = [&](const RppFade& f, bool in) {
        if (f.length <= 0) return;
        const float fx0 = in ? r.getX() : xOfFile(it.position + it.length - f.length - off);
        const float fx1 = in ? xOfFile(it.position + f.length - off) : r.getRight();
        if (fx1 - fx0 < 1.0f) return;
        juce::Path curve, shade;
        shade.startNewSubPath(fx0, r.getY());
        bool first = true;
        for (float x = fx0; x <= fx1; x += 1.0f) {
            const double u = (x - fx0) / std::max(1.0f, fx1 - fx0);
            const double gn = rppFadeGain(f, in ? u : 1.0 - u);
            const float y = r.getBottom() - (float)gn * r.getHeight();
            if (first) { curve.startNewSubPath(x, y); first = false; } else curve.lineTo(x, y);
            shade.lineTo(x, y);
        }
        shade.lineTo(fx1, r.getY()); shade.closeSubPath();
        g.setColour(juce::Colours::black.withAlpha(0.28f)); g.fillPath(shade);
        g.setColour(p.viewerText.withAlpha(0.85f)); g.strokePath(curve, juce::PathStrokeType(1.3f));
    };
    fade(it.fadeIn, true);
    fade(it.fadeOut, false);
    g.setColour(playing ? p.accent : base.brighter(0.3f).withAlpha(dim ? 0.4f : 0.9f));
    g.drawRoundedRectangle(r.reduced(0.5f), 3.0f, playing ? 1.8f : 1.0f);
    // texts: the name left; gain, polarity and FX right
    if (r.getHeight() >= 16.0f) {
        const float l = std::max(r.getX(), ax.getStart()), rt = std::min(r.getRight(), ax.getEnd());
        auto tr2 = juce::Rectangle<float>(l + 5.0f, r.getY() + 1.0f, rt - l - 10.0f, 14.0f);
        juce::String right;
        if (std::abs(it.gain) < 0.9994 || std::abs(it.gain) > 1.0006) right << dbText(it.gain);
        if (it.gain < 0) right << (right.isEmpty() ? "" : "  ") << juce::String::fromUTF8("\xc3\x98");   // i18n: no (polarity)
        if (!it.takeFx.empty()) right << (right.isEmpty() ? "" : "  ") << "FX " << (int)it.takeFx.size();   // i18n: no
        const float rw = right.isEmpty() ? 0.0f : (float)juce::GlyphArrangement::getStringWidthInt(uiFont(10.0f, true), right) + 8.0f;
        if (rw > 0 && tr2.getWidth() > rw + 30) {
            auto rr = tr2.removeFromRight(rw);
            g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(rr, 3.0f);
            g.setFont(uiFont(10.0f, true));
            g.setColour(juce::Colour(0xffffd36b)); g.drawText(right, rr, juce::Justification::centred, false);
        }
        if (tr2.getWidth() > 24) {
            g.setFont(uiFont(10.5f)); g.setColour(p.viewerText.withAlpha(dim ? 0.45f : 0.95f));
            g.drawText(juce::String::fromUTF8(it.name.c_str()), tr2, juce::Justification::centredLeft, true);
        }
    }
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
    const juce::Colour volC(0xff6fdc8c), panC(0xffff9f5a);

    // header: the project's name and its size; the buttons are on the right
    {
        auto h = getLocalBounds().removeFromTop(kHeader).reduced(12, 0);
        h.setRight(startBtn.getX() - 12);
        g.setFont(uiFont(12.5f, true)); g.setColour(p.viewerText);
        const juce::String name = "REAPER · "_u + item->rppFile.getFileName();   // i18n: no
        const int nw = std::min(h.getWidth(), juce::GlyphArrangement::getStringWidthInt(uiFont(12.5f, true), name) + 8);
        g.drawText(name, h.removeFromLeft(nw), juce::Justification::centredLeft, true);
        const juce::String cnt = TF("{1} tracks, {2} items", (int)pr.tracks.size(), pr.itemCount());
        g.setFont(uiFont(11.5f)); g.setColour(p.viewerText.withAlpha(0.6f));
        if (juce::GlyphArrangement::getStringWidthInt(uiFont(11.5f), cnt) + 10 <= h.getWidth())
            g.drawText(cnt, h.withTrimmedLeft(10), juce::Justification::centredLeft, false);
    }
    updateScrollBar();
    // the tracks in view, and those REAPER hides (hidden or in a collapsed folder): counted, so nothing goes unnoticed
    int firstShown = -1, lastShown = -1, shownCount = 0, hiddenCount = 0;
    for (int t = 0; t < (int)pr.tracks.size(); ++t) {
        if (pr.tracks[(size_t)t].hidden) { ++hiddenCount; continue; }
        ++shownCount;
        if (!laneRect(t).isEmpty()) { if (firstShown < 0) firstShown = shownCount; lastShown = shownCount; }
    }
    // status: project timecode, the offset, the items playing now; how far down when there are more tracks
    juce::StringArray now;
    for (const auto& tr : pr.tracks)
        for (const auto& it : tr.items)
            if (!it.muted && !tr.muted && proj >= it.position && proj < it.position + it.length) now.addIfNotAlreadyThere(juce::String::fromUTF8(it.name.c_str()));
    {
        auto st = getLocalBounds().withTrimmedTop(kHeader).removeFromTop(kStatus).reduced(12, 0);
        st.setRight(std::min(volAll.getX(), flatterBtn.getX()) - 10);   // left of the zoom buttons
        if (vbar.isVisible() || hiddenCount > 0) {
            juce::String note = vbar.isVisible() ? TF("tracks {1}-{2} of {3} · scroll", firstShown, lastShown, shownCount) : juce::String();
            if (hiddenCount > 0) note << (note.isEmpty() ? "" : " · "_u) << TF("{1} hidden in REAPER", hiddenCount);
            g.setFont(uiFont(10.5f)); g.setColour(p.viewerText.withAlpha(0.6f));
            const int nw = juce::GlyphArrangement::getStringWidthInt(uiFont(10.5f), note) + 8;
            g.drawText(note, st.removeFromRight(nw), juce::Justification::centredRight, false);
            st.removeFromRight(10);
        }
        g.setFont(monoFont(11.5f, false)); g.setColour(p.mint);
        const juce::String a = TF("RPP {1}", tc(pr.projectTcOffset + proj));
        const int aw = juce::GlyphArrangement::getStringWidthInt(monoFont(11.5f, false), a) + 16;
        g.drawText(a, st.removeFromLeft(aw), juce::Justification::centredLeft, false);
        const juce::String b = item->rppFrames == 0 ? TF("offset {1}", tc(off, true)) : TF("offset {1} (corrected)", tc(off, true));
        g.setFont(uiFont(11.5f)); g.setColour(p.viewerText.withAlpha(0.75f));
        const int bw = juce::GlyphArrangement::getStringWidthInt(uiFont(11.5f), b) + 16;
        g.drawText(b, st.removeFromLeft(bw), juce::Justification::centredLeft, true);
        if (!now.isEmpty()) { g.setColour(p.viewerText); g.drawText(TF("now: {1}", now.joinIntoString(", ")), st, juce::Justification::centredLeft, true); }
    }
    const auto la = lanesArea();
    const auto ax = getTimeAxis ? getTimeAxis() : juce::Range<float>(160.0f, (float)la.getRight());
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(la);
    // regions behind everything, markers as lines
    for (const auto& m : pr.markers) {
        const float x = xOfFile(m.position - off);
        if (m.end >= 0) {
            const float x2 = xOfFile(m.end - off);
            if (x2 < ax.getStart() || x > ax.getEnd()) continue;
            g.setColour(p.viewerText.withAlpha(0.05f));
            g.fillRect(juce::Rectangle<float>(std::max(x, ax.getStart()), (float)la.getY(), std::min(x2, ax.getEnd()) - std::max(x, ax.getStart()), (float)la.getHeight()));
        } else if (x >= ax.getStart() && x <= ax.getEnd()) { g.setColour(p.coral.withAlpha(0.7f)); g.fillRect(x, (float)la.getY(), 1.0f, (float)la.getHeight()); }
    }
    for (int ti = 0; ti < (int)pr.tracks.size(); ++ti) {
        const auto& tr = pr.tracks[(size_t)ti];
        const auto lane = laneRect(ti);
        if (lane.isEmpty()) continue;   // hidden in REAPER, or scrolled away
        if (rppColourToRgb(tr.colour) >= 0) { g.setColour(rppColour(tr.colour, p.viewer).withAlpha(0.07f)); g.fillRect(lane); }   // REAPER tints the lane
        if (ti == selTrack) { g.setColour(p.accent.withAlpha(0.07f)); g.fillRect(lane); }
        g.setColour(p.viewerLine.withAlpha(0.6f)); g.fillRect(lane.getX() + 6, lane.getBottom() - 1, lane.getWidth() - 12, 1);
        // items (later ones on top, so a crossfade shows both curves)
        for (const auto& it : tr.items) {
            const float x0 = xOfFile(it.position - off), x1 = xOfFile(it.position + it.length - off);
            if (x1 < ax.getStart() || x0 > ax.getEnd()) continue;
            drawItem(g, tr, it, juce::Rectangle<float>(x0, (float)lane.getY() + 2.0f, std::max(1.0f, x1 - x0), (float)lane.getHeight() - 4.0f), off, proj, ax);
        }
        // envelopes (V / P): the track's over the lane, the items' inside their items
        const auto lr = lane.toFloat().reduced(0.0f, 2.0f).withX(ax.getStart()).withWidth(ax.getLength());
        for (bool pan : { false, true }) {
            if (!(pan ? showPan : showVol).count(ti)) continue;
            const juce::Colour c = pan ? panC : volC;
            drawEnvelope(g, pan ? tr.panEnv : tr.volEnv, pan, 0.0, lr, off, ax, c);
            for (const auto& it : tr.items) {
                const auto& e = pan ? it.panEnv : it.volEnv;
                if (e.empty()) continue;
                const float x0 = xOfFile(it.position - off), x1 = xOfFile(it.position + it.length - off);
                if (x1 < ax.getStart() || x0 > ax.getEnd()) continue;
                drawEnvelope(g, e, pan, it.position, lr.withX(std::max(x0, ax.getStart())).withRight(std::min(x1, ax.getEnd())), off, ax, c.brighter(0.4f));
            }
        }
        // the track header on the left: colour, name (folders indented), M, FX, V / P
        auto hr = headerRect(ti);
        g.setColour(p.viewer); g.fillRect(juce::Rectangle<int>(la.getX(), lane.getY(), (int)ax.getStart() - la.getX(), lane.getHeight() - 1));
        g.setColour(ti == selTrack ? p.accent.withAlpha(0.22f) : p.viewerLine.withAlpha(0.35f)); g.fillRoundedRectangle(hr.toFloat(), 4.0f);
        g.setColour(rppColour(tr.colour, p.viewerLine)); g.fillRoundedRectangle(hr.removeFromLeft(4).toFloat(), 2.0f);
        hr.removeFromLeft(4 + std::min(3, tr.depth) * 8);
        for (bool pan : { true, false }) {   // V and P on the right (only when the track has that envelope)
            const auto& e = pan ? tr.panEnv : tr.volEnv;
            if (e.empty()) continue;
            const auto b = envButton(ti, pan);
            const bool on = (pan ? showPan : showVol).count(ti) > 0;
            g.setColour(on ? (pan ? panC : volC) : p.viewerText.withAlpha(0.15f)); g.fillRoundedRectangle(b.toFloat(), 3.0f);
            g.setColour(on ? juce::Colours::black : p.viewerText.withAlpha(0.8f)); g.setFont(uiFont(10.0f, true));
            g.drawText(pan ? "P" : "V", b, juce::Justification::centred, false);   // i18n: no
        }
        hr.setRight(envButton(ti, false).getX() - 4);
        juce::String chips;
        if (tr.muted) chips << "M ";   // i18n: no
        if (!tr.fx.empty()) chips << "FX " << (int)tr.fx.size();   // i18n: no
        chips = chips.trim();
        const int cw = chips.isEmpty() ? 0 : juce::GlyphArrangement::getStringWidthInt(uiFont(9.5f, true), chips) + 8;
        if (cw > 0 && hr.getWidth() > cw + 30) {
            auto cr = hr.removeFromRight(cw).toFloat().withSizeKeepingCentre((float)cw, 14.0f);
            g.setColour(tr.muted ? p.fail.withAlpha(0.8f) : juce::Colour(0xffffd36b).withAlpha(0.85f)); g.fillRoundedRectangle(cr, 3.0f);
            g.setFont(uiFont(9.5f, true));
            g.setColour(juce::Colours::black); g.drawText(chips, cr, juce::Justification::centred, false);
            hr.removeFromRight(4);
        }
        const juce::String tn = juce::String::fromUTF8(tr.name.c_str()).isNotEmpty() ? juce::String::fromUTF8(tr.name.c_str()) : TF("Track {1}", ti + 1);
        g.setFont(uiFont(11.0f, true)); g.setColour(p.viewerText.withAlpha(tr.muted ? 0.5f : 0.9f));
        g.drawText(tn, hr.withTrimmedLeft(2), juce::Justification::centredLeft, true);
    }
    // the playhead
    const float px = xOfFile(t);
    if (px >= ax.getStart() && px <= ax.getEnd()) { g.setColour(p.mint); g.fillRect(px - 1.0f, (float)la.getY(), 2.0f, (float)la.getHeight()); }
}

// ---- mouse and keys ----

juce::String ProjectView::trackHint(const RppTrack& tr) const {
    const juce::String pan = std::abs(tr.pan) < 0.005 ? T("centre") : juce::String((int)std::lround(std::abs(tr.pan) * 100)) + (tr.pan < 0 ? "% L" : "% R");   // i18n: no
    juce::String h = TF("Track {1} · volume {2}, pan {3}", juce::String::fromUTF8(tr.name.c_str()), dbText(tr.volume), pan);
    if (tr.muted) h << " · "_u << T("muted");
    if (!tr.fx.empty()) {
        juce::StringArray fx;
        for (size_t i = 0; i < tr.fx.size(); ++i) fx.add(juce::String::fromUTF8(tr.fx[i].c_str()) + (i < tr.fxBypassed.size() && tr.fxBypassed[i] ? " (" + T("bypassed") + ")" : juce::String()));
        h << " · "_u << TF("FX: {1}", fx.joinIntoString(", "));
    }
    h << " · "_u << T("click: select, then V / P show its envelopes");
    return h;
}

juce::String ProjectView::itemHint(const RppTrack&, const RppItem& it) const {
    juce::String h = juce::String::fromUTF8(it.name.c_str());
    h << " · "_u << dbText(it.gain);
    if (it.gain < 0) h << " · "_u << T("polarity inverted");
    if (it.muted) h << " · "_u << T("muted");
    if (it.fadeIn.length > 0) h << " · "_u << TF("fade in {1} s", juce::String(it.fadeIn.length, 2));
    if (it.fadeOut.length > 0) h << " · "_u << TF("fade out {1} s", juce::String(it.fadeOut.length, 2));
    if (std::abs(it.playRate - 1.0) > 1e-6) h << " · "_u << TF("rate {1}", juce::String(it.playRate, 3));
    if (!it.takeFx.empty()) {
        juce::StringArray fx; for (auto& f : it.takeFx) fx.add(juce::String::fromUTF8(f.c_str()));
        h << " · "_u << TF("take FX: {1}", fx.joinIntoString(", "));
    }
    if (const auto ct = channelText(peaksFor(it.sourceFile), it.chanMode); ct.isNotEmpty()) h << " · "_u << ct;
    if (!it.sourceFile.empty()) h << " · "_u << juce::String::fromUTF8(lowerName(it.sourceFile).c_str()) << (peaksFor(it.sourceFile) ? juce::String() : " (" + T("file not found") + ")");
    return h;
}

void ProjectView::mouseDown(const juce::MouseEvent& e) {
    if (!item || !item->rpp) return;
    const auto& pr = *item->rpp;
    const auto la = lanesArea();
    if (!la.contains(e.getPosition())) return;
    const auto ax = getTimeAxis ? getTimeAxis() : juce::Range<float>(160.0f, (float)la.getRight());
    const int ti = trackAt(e.y);
    if (e.x < ax.getStart()) {   // the track header: V / P buttons, else select the track
        if (ti < 0 || ti >= (int)pr.tracks.size()) return;
        for (bool pan : { false, true })
            if (envButton(ti, pan).expanded(2).contains(e.getPosition()) && !(pan ? pr.tracks[(size_t)ti].panEnv : pr.tracks[(size_t)ti].volEnv).empty()) {
                auto& s = pan ? showPan : showVol;
                if (s.count(ti)) s.erase(ti); else s.insert(ti);
                repaint(); return;
            }
        selTrack = selTrack == ti ? -1 : ti;
        repaint();
        return;
    }
    if (onSeek) onSeek(std::max(0.0, fileOfX((float)e.x)));
}
void ProjectView::mouseDrag(const juce::MouseEvent& e) {
    const auto ax = getTimeAxis ? getTimeAxis() : juce::Range<float>(160.0f, (float)getWidth());
    if ((float)e.getMouseDownX() >= ax.getStart() && lanesArea().contains(e.getMouseDownPosition()) && onSeek) onSeek(std::max(0.0, fileOfX((float)e.x)));
}
void ProjectView::mouseMove(const juce::MouseEvent& e) {
    juce::String hint = juce::String::fromUTF8(N("REAPER project of this file · the sound stays the file's. Start: where the file begins in the project; correct it with the frame and second buttons"));
    if (item && item->rpp && lanesArea().contains(e.getPosition())) {
        const auto& pr = *item->rpp;
        const auto ax = getTimeAxis ? getTimeAxis() : juce::Range<float>(160.0f, (float)getWidth());
        const int ti = trackAt(e.y);
        if (ti >= 0 && ti < (int)pr.tracks.size()) {
            const auto& tr = pr.tracks[(size_t)ti];
            if (e.x < ax.getStart()) hint = trackHint(tr);
            else {
                hint = juce::String::fromUTF8(N("REAPER project · its items on the file's time line; lit: what plays now. Click: playhead here. Scroll: more tracks"));
                const double pt = fileOfX((float)e.x) + offsetSeconds();
                for (auto i = tr.items.rbegin(); i != tr.items.rend(); ++i)
                    if (pt >= i->position && pt < i->position + i->length) { hint = itemHint(tr, *i); break; }
            }
        }
    }
    getProperties().set("hint", hint);
}
void ProjectView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (!item || !item->rpp) return;
    if (e.mods.isAltDown()) { zoomTracks(w.deltaY > 0 ? 1 : w.deltaY < 0 ? -1 : 0); return; }   // Alt: the track height
    scrollY -= (int)std::round(w.deltaY * 160.0f);   // pixel by pixel, as in REAPER
    updateScrollBar();
    repaint();
}

void ProjectView::mouseDoubleClick(const juce::MouseEvent& e) {
    if (!item || !item->rpp) return;
    const auto ax = getTimeAxis ? getTimeAxis() : juce::Range<float>(160.0f, (float)getWidth());
    const int ti = trackAt(e.y);
    if (ti < 0 || e.x >= ax.getStart()) return;
    if (tall.count(ti)) tall.erase(ti); else tall.insert(ti);   // that track three times as high, or back
    updateScrollBar();
    repaint();
}

// V / P: the selected track's envelope; without a selected track: all tracks
bool ProjectView::handleKey(const juce::KeyPress& k) {
    if (!item || !item->rpp || k.getModifiers().isCommandDown() || k.getModifiers().isCtrlDown() || k.getModifiers().isAltDown()) return false;
    const auto c = juce::CharacterFunctions::toLowerCase(k.getTextCharacter() != 0 ? k.getTextCharacter() : (juce::juce_wchar)k.getKeyCode());
    if (c != 'v' && c != 'p') return false;
    auto& s = c == 'p' ? showPan : showVol;
    if (selTrack >= 0) { if (s.count(selTrack)) s.erase(selTrack); else s.insert(selTrack); }
    else toggleAll(c == 'p');
    repaint();
    return true;
}
bool ProjectView::keyPressed(const juce::KeyPress& k) { return handleKey(k); }

} // namespace mark
