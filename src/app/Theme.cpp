#include "Theme.h"
#include "MarkData.h"

namespace mark {

static juce::Colour hex(juce::uint32 rgb) { return juce::Colour(0xff000000u | rgb); }

static Palette makeDark() {
    Palette p;
    p.dark = true;
    p.bg = hex(0x1c1d1f); p.pn = hex(0x2a2c2f); p.tb = hex(0x35383b); p.ln = hex(0x44484d);
    p.ink = hex(0xececec); p.mu = hex(0xa3a7ac); p.btn = hex(0x3e4245); p.btnHi = hex(0x4a4e52); p.zeb = hex(0x2f3134);
    p.accent = hex(0x8cc8f2); p.accentInk = hex(0x0f2638);
    p.sel = hex(0x2f5675); p.selInk = hex(0xffffff);
    p.mint = hex(0x8fe3b0); p.coral = hex(0xf59a6b); p.failMark = hex(0xff6b5f);
    p.fail = hex(0xd9534a); p.warn = hex(0xe8955a); p.pass = hex(0x5aa86a); p.info = hex(0x6b7d8f);
    p.viewer = hex(0x0e0f10); p.viewerLine = hex(0x23272b); p.viewerText = hex(0x9aa0a6); p.wave = hex(0xbfc6cc);
    return p;
}

static Palette makeLight() {
    Palette p = makeDark();   // the viewer, the markers and the accents stay
    p.dark = false;
    // light = white: background, panels and bars are white, only thin lines separate (no grey themes)
    p.bg = hex(0xffffff); p.pn = hex(0xffffff); p.tb = hex(0xffffff); p.ln = hex(0xd5d9dd);
    p.ink = hex(0x1e2124); p.mu = hex(0x596067); p.btn = hex(0xffffff); p.btnHi = hex(0xeef5fb); p.zeb = hex(0xffffff);
    p.fail = hex(0xb3372e); p.pass = hex(0x2f7a43); p.warn = hex(0xc96f2e);
    return p;
}

static Palette g_pal = makeDark();
const Palette& pal() { return g_pal; }
void setDarkPalette(bool dark) { g_pal = dark ? makeDark() : makeLight(); }

namespace {
struct Faces {
    juce::Typeface::Ptr regular, semibold, mono, monoMedium;
    Faces() {
        regular = juce::Typeface::createSystemTypefaceFor(MarkData::Mulish400_ttf, (size_t)MarkData::Mulish400_ttfSize);
        semibold = juce::Typeface::createSystemTypefaceFor(MarkData::Mulish600_ttf, (size_t)MarkData::Mulish600_ttfSize);
        mono = juce::Typeface::createSystemTypefaceFor(MarkData::RedHatMono400_ttf, (size_t)MarkData::RedHatMono400_ttfSize);
        monoMedium = juce::Typeface::createSystemTypefaceFor(MarkData::RedHatMono500_ttf, (size_t)MarkData::RedHatMono500_ttfSize);
    }
};
Faces& faces() { static Faces f; return f; }
}

// every size in the code is multiplied by this: readable on 4K screens too (and View > Interface size scales all)
static constexpr float kTextScale = 1.25f;
juce::Font uiFont(float size, bool semibold) {
    return juce::Font(juce::FontOptions(semibold ? faces().semibold : faces().regular).withHeight(size * kTextScale));
}
juce::Font monoFont(float size, bool medium) {
    return juce::Font(juce::FontOptions(medium ? faces().monoMedium : faces().mono).withHeight(size * kTextScale));
}

void recolourTextEditors(juce::Component& c) {
    if (auto* e = dynamic_cast<juce::TextEditor*>(&c)) e->applyColourToAllText(pal().ink);
    for (auto* ch : c.getChildren()) recolourTextEditors(*ch);
}

void drawPanel(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, float radius) {
    g.setColour(fill);
    g.fillRoundedRectangle(r, radius);
    g.setColour(pal().ln);
    g.drawRoundedRectangle(r.reduced(0.5f), radius, 1.0f);
}

void drawChip(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, juce::Colour c) {
    g.setColour(c);
    g.fillRoundedRectangle(r, r.getHeight() * 0.5f);
    g.setColour(juce::Colours::white);
    g.setFont(uiFont(10.5f, true));
    g.drawText(text, r, juce::Justification::centred, false);
}

// ---------------------------------------------------------------------------------------------------------------------
Lnf::Lnf() { refresh(); }

void Lnf::refresh() {
    const auto& p = pal();
    setColour(juce::ResizableWindow::backgroundColourId, p.bg);
    setColour(juce::DocumentWindow::textColourId, p.ink);
    setColour(juce::TextButton::buttonColourId, p.btn);
    setColour(juce::TextButton::buttonOnColourId, p.accent);
    setColour(juce::TextButton::textColourOffId, p.ink);
    setColour(juce::TextButton::textColourOnId, p.accentInk);
    setColour(juce::ComboBox::backgroundColourId, p.btn);
    setColour(juce::ComboBox::textColourId, p.ink);
    setColour(juce::ComboBox::outlineColourId, p.ln);
    setColour(juce::ComboBox::arrowColourId, p.mu);
    setColour(juce::PopupMenu::backgroundColourId, p.pn);
    setColour(juce::PopupMenu::textColourId, p.ink);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, p.sel);
    setColour(juce::PopupMenu::highlightedTextColourId, p.selInk);
    setColour(juce::PopupMenu::headerTextColourId, p.mu);
    setColour(juce::TextEditor::backgroundColourId, p.pn);
    setColour(juce::TextEditor::textColourId, p.ink);
    setColour(juce::TextEditor::outlineColourId, p.ln);
    setColour(juce::TextEditor::focusedOutlineColourId, p.accent);
    setColour(juce::TextEditor::highlightColourId, p.sel);
    setColour(juce::TextEditor::highlightedTextColourId, p.selInk);
    setColour(juce::CaretComponent::caretColourId, p.ink);
    setColour(juce::ListBox::backgroundColourId, p.pn);
    setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    setColour(juce::ScrollBar::thumbColourId, p.mu.withAlpha(0.5f));
    setColour(juce::Label::textColourId, p.ink);
    setColour(juce::TooltipWindow::backgroundColourId, p.pn);
    setColour(juce::TooltipWindow::textColourId, p.ink);
    setColour(juce::AlertWindow::backgroundColourId, p.pn);
    setColour(juce::AlertWindow::textColourId, p.ink);
    setColour(juce::AlertWindow::outlineColourId, p.ln);
}

juce::Typeface::Ptr Lnf::getTypefaceForFont(const juce::Font& f) {
    // every font without a face of its own is Mulish (menus, dialogs, labels)
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName() || f.getTypefaceName() == "<Sans-Serif>")
        return f.isBold() ? faces().semibold : faces().regular;
    if (f.getTypefaceName() == juce::Font::getDefaultMonospacedFontName()) return faces().mono;
    return LookAndFeel_V4::getTypefaceForFont(f);
}

juce::Font Lnf::getTextButtonFont(juce::TextButton&, int) { return uiFont(12.0f, true); }

void Lnf::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) {
    const auto& p = pal();
    auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    const bool primary = b.getToggleState() || (bool)b.getProperties()["primary"];
    juce::Colour fill = primary ? p.accent : (over ? p.btnHi : p.btn);
    const bool ownFill = b.getToggleState() && b.getProperties().contains("fill");   // e.g. the QC verdict colours
    if (ownFill) fill = juce::Colour((juce::uint32)(juce::int64)b.getProperties()["fill"]);
    if (down) fill = fill.darker(0.08f);
    if (!b.isEnabled()) fill = fill.withMultipliedAlpha(0.5f);
    const int flags = b.getConnectedEdgeFlags();
    const float rad = 8.0f;
    juce::Path path;
    path.addRoundedRectangle(r.getX(), r.getY(), r.getWidth(), r.getHeight(), rad, rad,
                             !(flags & (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnTop)),
                             !(flags & (juce::Button::ConnectedOnRight | juce::Button::ConnectedOnTop)),
                             !(flags & (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnBottom)),
                             !(flags & (juce::Button::ConnectedOnRight | juce::Button::ConnectedOnBottom)));
    g.setColour(fill);
    g.fillPath(path);
    g.setColour(ownFill ? fill.darker(0.15f) : primary ? p.accent.darker(0.15f) : p.ln);
    g.strokePath(path, juce::PathStrokeType(1.0f));
}

void Lnf::drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool over, bool) {
    const auto& p = pal();
    const float box = 18.0f;
    const auto r = juce::Rectangle<float>(2.0f, (b.getHeight() - box) * 0.5f, box, box);
    const bool on = b.getToggleState();
    g.setColour(on ? p.accent : (over ? p.btnHi : p.btn));
    g.fillRoundedRectangle(r, 4.0f);
    g.setColour(on ? p.accent.darker(0.15f) : p.mu.withAlpha(0.7f));
    g.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);
    if (on) {
        juce::Path tick;
        tick.startNewSubPath(r.getX() + 4.5f, r.getCentreY() + 0.5f);
        tick.lineTo(r.getX() + 7.8f, r.getBottom() - 5.0f);
        tick.lineTo(r.getRight() - 4.0f, r.getY() + 5.0f);
        g.setColour(p.accentInk);
        g.strokePath(tick, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour(b.isEnabled() ? (on ? p.ink : p.mu) : p.mu.withAlpha(0.5f));
    g.setFont(uiFont(12.5f));
    g.drawText(b.getButtonText(), (int)r.getRight() + 10, 0, b.getWidth() - (int)r.getRight() - 10, b.getHeight(), juce::Justification::centredLeft, true);
}

// small drawn icons (no font has the same triangles on every system)
static juce::Path iconPath(const juce::String& icon, juce::Rectangle<float> r) {
    juce::Path p;
    const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    if (icon == "play") p.addTriangle(x + w * 0.15f, y, x + w * 0.15f, y + h, x + w * 0.95f, y + h * 0.5f);
    else if (icon == "stop") p.addRectangle(x + w * 0.1f, y + h * 0.1f, w * 0.8f, h * 0.8f);
    else if (icon == "prev") { p.addTriangle(x + w, y, x + w, y + h, x + w * 0.25f, y + h * 0.5f); p.addRectangle(x, y, w * 0.16f, h); }
    else if (icon == "next") { p.addTriangle(x, y, x, y + h, x + w * 0.75f, y + h * 0.5f); p.addRectangle(x + w * 0.84f, y, w * 0.16f, h); }
    // files: two triangles (rewind / fast forward), the markers have one with a bar
    else if (icon == "prevfile") { p.addTriangle(x + w * 0.55f, y, x + w * 0.55f, y + h, x - w * 0.05f, y + h * 0.5f); p.addTriangle(x + w * 1.15f, y, x + w * 1.15f, y + h, x + w * 0.55f, y + h * 0.5f); }
    else if (icon == "nextfile") { p.addTriangle(x - w * 0.15f, y, x - w * 0.15f, y + h, x + w * 0.45f, y + h * 0.5f); p.addTriangle(x + w * 0.45f, y, x + w * 0.45f, y + h, x + w * 1.05f, y + h * 0.5f); }
    return p;
}

void Lnf::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) {
    const auto& p = pal();
    const bool primary = b.getToggleState() || (bool)b.getProperties()["primary"];
    const juce::Font f = getTextButtonFont(b, b.getHeight());
    g.setFont(f);
    const bool ownFill = b.getToggleState() && b.getProperties().contains("fill");
    g.setColour((ownFill ? juce::Colours::white : primary ? p.accentInk : p.ink).withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.5f));
    const juce::String icon = b.getProperties()["icon"].toString();
    if (icon.isEmpty()) { g.drawFittedText(b.getButtonText(), b.getLocalBounds().reduced(8, 0), juce::Justification::centred, 1, 0.9f); return; }
    const float isz = 10.0f, gap = b.getButtonText().isEmpty() ? 0.0f : 7.0f;
    const float tw = (float)juce::GlyphArrangement::getStringWidthInt(f, b.getButtonText());
    const bool after = (bool)b.getProperties()["iconAfter"];
    const float total = isz + gap + tw, x0 = ((float)b.getWidth() - total) * 0.5f, cy = (float)b.getHeight() * 0.5f;
    const float ix = after ? x0 + tw + gap : x0, tx = after ? x0 : x0 + isz + gap;
    g.fillPath(iconPath(icon, { ix, cy - isz * 0.5f, isz, isz }));
    g.drawText(b.getButtonText(), juce::Rectangle<float>(tx, 0.0f, tw + 2.0f, (float)b.getHeight()), juce::Justification::centredLeft, false);
}

void Lnf::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) {
    const auto& p = pal();
    auto r = juce::Rectangle<float>(0, 0, (float)w, (float)h).reduced(0.5f);
    g.setColour(p.btn); g.fillRoundedRectangle(r, 8.0f);
    g.setColour(p.ln); g.drawRoundedRectangle(r, 8.0f, 1.0f);
    juce::Path arrow;
    const float cx = (float)w - 14.0f, cy = (float)h * 0.5f;
    arrow.startNewSubPath(cx - 4.0f, cy - 2.0f); arrow.lineTo(cx, cy + 2.5f); arrow.lineTo(cx + 4.0f, cy - 2.0f);
    g.setColour(p.mu); g.strokePath(arrow, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font Lnf::getComboBoxFont(juce::ComboBox&) { return uiFont(12.5f); }
void Lnf::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    label.setBounds(4, 1, box.getWidth() - 28, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}
juce::Font Lnf::getPopupMenuFont() { return uiFont(13.0f); }
void Lnf::drawPopupMenuBackground(juce::Graphics& g, int w, int h) {
    g.fillAll(pal().pn);
    g.setColour(pal().ln); g.drawRect(0, 0, w, h);
}
void Lnf::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int ts, int tsz, bool over, bool) {
    juce::Rectangle<float> t = vertical ? juce::Rectangle<float>((float)x + 2, (float)ts, (float)w - 4, (float)tsz)
                                        : juce::Rectangle<float>((float)ts, (float)y + 2, (float)tsz, (float)h - 4);
    g.setColour(pal().mu.withAlpha(over ? 0.7f : 0.45f));
    g.fillRoundedRectangle(t, 3.0f);
}

} // namespace mark
