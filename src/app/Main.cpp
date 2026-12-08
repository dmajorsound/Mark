// MARK - QC, feedback and grading of student sound submissions. dmajorsound.
#include "MainComponent.h"
#include "Lang.h"
#include "MarkData.h"

namespace mark {

class MainWindow : public juce::DocumentWindow {
public:
    MainWindow() : DocumentWindow("MARK", pal().bg, DocumentWindow::allButtons) {
        setUsingNativeTitleBar(true);
        content = new MainComponent(true);
        setContentOwned(content, true);
        setResizable(true, true);
        setResizeLimits(1100, 700, 10000, 10000);
        centreWithSize(1280, 840);
        if (auto ic = juce::ImageCache::getFromMemory(MarkData::MARK_icon_png, MarkData::MARK_icon_pngSize); ic.isValid()) setIcon(ic);
        setVisible(true);
    }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    MainComponent* content = nullptr;
};

class App : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "MARK"; }
    const juce::String getApplicationVersion() override { return MARK_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return false; }
    void initialise(const juce::String& cmd) override {
        initLanguageFromSettings();   // before any window: their texts are made in MARK's language
        window = std::make_unique<MainWindow>();
        open(cmd);
    }
    void shutdown() override { window.reset(); }
    void systemRequestedQuit() override { quit(); }
    // files dropped on the Dock icon or opened with "Open With"
    void anotherInstanceStarted(const juce::String& cmd) override { open(cmd); }
private:
    void open(const juce::String& cmd) {
        if (!window || !window->content) return;
        juce::Array<juce::File> files;
        for (auto& a : juce::StringArray::fromTokens(cmd, true)) {
            const juce::File f(a.unquoted());
            if (juce::File::isAbsolutePath(a.unquoted()) && f.existsAsFile()) files.add(f);
        }
        if (!files.isEmpty()) { window->content->addFiles(files); window->content->showPage(MainComponent::Page::Review); }
    }
    std::unique_ptr<MainWindow> window;
};

} // namespace mark

START_JUCE_APPLICATION(mark::App)
