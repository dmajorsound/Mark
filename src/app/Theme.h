#pragma once
// MARK look: palette (dark / light), the built-in fonts (Mulish for text, Red Hat Mono for numbers) and the
// LookAndFeel. The fonts are compiled into the app, so text looks the same on macOS and Windows.
#include <juce_gui_basics/juce_gui_basics.h>

namespace mark {

// text with non-ASCII characters ("·", "−"): always read as UTF-8, the same on macOS and Windows
inline juce::String operator""_u(const char* s, size_t n) { return juce::String::fromUTF8(s, (int)n); }

struct Palette {
    bool dark = true;
    juce::Colour bg, pn, tb, ln, ink, mu, btn, btnHi, zeb;
    juce::Colour accent, accentInk;      // light blue primary buttons / toggles, dark text on them
    juce::Colour sel, selInk;            // selected rows
    juce::Colour mint, coral, failMark;  // playhead + overlays, markers, failed markers
    juce::Colour fail, warn, pass, info; // status chips
    juce::Colour viewer, viewerLine, viewerText, wave;   // the X-ray viewer stays dark in both modes
};

const Palette& pal();
void setDarkPalette(bool dark);

enum class ThemeMode { System, Dark, Light };

juce::Font uiFont(float size, bool semibold = false);
juce::Font monoFont(float size, bool medium = true);

// after a change of the look: every text editor below c gets the current text colour (typed text keeps its colour)
void recolourTextEditors(juce::Component& c);

// rounded panel with a 1 px line
void drawPanel(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, float radius = 10.0f);
// small status pill: Pass / Warn / Fail / Info
void drawChip(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, juce::Colour c);

class Lnf : public juce::LookAndFeel_V4 {
public:
    Lnf();
    void refresh();   // after a palette change
    juce::Typeface::Ptr getTypefaceForFont(const juce::Font&) override;
    juce::Font getTextButtonFont(juce::TextButton&, int) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawComboBox(juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground(juce::Graphics&, int w, int h) override;
    void drawScrollbar(juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize, bool over, bool down) override;
    int getDefaultScrollbarWidth() override { return 10; }
    // checkbox: rounded square, accent fill + tick when on, text in ink
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
};

} // namespace mark
