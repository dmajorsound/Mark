#pragma once
// The X-ray viewer: ruler, marker lane, spectrogram (X-ray view) or waveform (Wave view), short-term loudness curve.
// Every element has its own band, so text, markers and graphics never lie on top of each other.
#include "Library.h"
#include "Theme.h"

namespace mark {

class Viewer : public juce::Component, private juce::Timer {
public:
    Viewer();
    ~Viewer() override;
private:
    void timerCallback() override { repaint(); }   // the moving bar while the file is analysed
public:
    enum class Mode { Wave, Xray };
    static juce::StringArray colormapNames();

    void setItem(Item* it);
    void setMode(Mode m) { mode = m; repaint(); }
    Mode getMode() const { return mode; }
    void setColormap(int i);
    int getColormap() const { return cmap; }
    void setPlayhead(double sec, bool follow);
    void setSelectedMarker(int id) { selId = id; repaint(); }
    void setFps(double f) { fps = f; repaint(); }
    bool studio = false;
    void setTarget(double lufs);   // the preset's loudness target (dashed line)
    // the preset's parameters that are not active: their values are left out of the header line
    // the marker filter of the marker list (MarkerKind bits, Panels.h): only these markers show
    void setMarkerFilter(int kinds) { markerFilter = kinds; repaint(); }
    int markerFilter = 15;
    void setInactive(std::vector<std::string> ids) { inactive = std::move(ids); repaint(); }
    std::vector<std::string> inactive;

    void zoomTime(double factor);            // > 1 zooms in, around the playhead when it is in view
    void zoomHeight(double factor);
    void showAll();
    double visibleStart() const { return v0; }
    double visibleLength() const { return vlen; }
    juce::Range<float> timeAxisX() const { const auto l = layout(); return { l.inner.getX(), l.inner.getRight() }; }   // where the time runs

    std::function<void(double)> onSeek;
    std::function<void(int)> onSelectMarker;          // marker id
    std::function<void(int)> onDeleteMarker;          // Alt+click on a marker
    std::function<void(float)> onSplitChanged;        // X-ray: the waveform's share of the height (-1 = normal)
    void setWaveShare(float s) { waveShare = s; repaint(); }
    float getWaveShare() const { return waveShare; }
    std::function<void(int, double)> onMoveMarker;    // id, new time (hand-set markers)
    std::function<void(int)> onEditMarker;

    void paint(juce::Graphics&) override;
    void resized() override {}
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove(const juce::MouseEvent&) override;

private:
    float waveShare = -1.0f;   // X-ray: waveform height / (spectrum + waveform); -1 = by the channel count
    bool splitting = false;
    bool onSplit(juce::Point<float> p) const;
    struct Layout { juce::Rectangle<float> panel, inner, gutter, ruler, lane, spec, wave, loud; };   // gutter: the scale labels, left of everything
    Layout layout() const;
    double duration() const;
    float xOf(double t, const juce::Rectangle<float>& area) const;
    double tOf(float x, const juce::Rectangle<float>& area) const;
    void clampView();
    struct Placed { int id; float x; int row; };
    std::vector<Placed> placeMarkers(const juce::Rectangle<float>& lane) const;
    int markerAt(juce::Point<float> p) const;
    void drawWave(juce::Graphics&, juce::Rectangle<float>, float gutterX) const;
    void drawLoudness(juce::Graphics&, juce::Rectangle<float>, float gutterX) const;
    void drawSpectro(juce::Graphics&, juce::Rectangle<float>, float gutterX);
    void drawRuler(juce::Graphics&, juce::Rectangle<float>) const;

    Item* item = nullptr;
    Mode mode = Mode::Xray;
    int cmap = 0;
    double target = -23.0, v0 = 0.0, vlen = 10.0, play = 0.0, fps = 25.0, heightZoom = 1.0;
    double knownDuration = -2.0;
    int selId = -1, dragId = -1;
    bool scrubbing = false;
    // the spectrogram images (overview of the file, and a sharp one of the zoomed range), coloured once per preset
    struct SpecImage { std::shared_ptr<const Spectro> src; int map = -1; juce::Image img; };
    SpecImage overviewImg, detailImg;
    const juce::Image& imageFor(SpecImage& si, const std::shared_ptr<const Spectro>& s);
    void drawSpecImage(juce::Graphics&, juce::Rectangle<float>, const juce::Image&, const Spectro&) const;
    // background worker for the sharp view of the visible range
    struct Detail;
    std::unique_ptr<Detail> detail;
    std::shared_ptr<const Spectro> detailSpec;
    const Item* detailFor = nullptr;
    void requestDetail(juce::Rectangle<float> area);
    double pendingT0 = -1, pendingT1 = -1;
    const Item* pendingFor = nullptr;
};

} // namespace mark
