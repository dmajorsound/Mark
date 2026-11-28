// Renders MARK's pages into PNG files (the build's visual check; also used for the screenshots before a release).
// Makes two test files: a clean stereo mix and one with typical student mistakes.
#include "../src/app/MainComponent.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <random>

using namespace mark;

static void writeWav(const juce::File& f, double fs, double seconds, bool faulty) {
    const int n = (int)(fs * seconds);
    juce::AudioBuffer<float> b(2, n);
    std::mt19937 rng(7);
    std::normal_distribution<float> nd(0.0f, 1.0f);
    float lp1 = 0, lp2 = 0;
    const double tau = juce::MathConstants<double>::twoPi;
    for (int i = 0; i < n; ++i) {
        const double t = i / fs;
        // a small "mix": bass notes, a melody with harmonics, hats, a noise atmo with a swell
        const double beat = std::fmod(t, 0.5);
        const double bassF = (std::fmod(t, 4.0) < 2.0) ? 55.0 : 73.4;
        double bass = 0.32 * std::sin(tau * bassF * t) * std::exp(-beat * 3.0);
        const double melF = 440.0 * std::pow(2.0, (double)((int)(t * 2) % 5) / 12.0 * 2.0);
        double mel = 0.0;
        for (int h = 1; h <= 6; ++h) mel += 0.09 / h * std::sin(tau * melF * h * t);
        mel *= 0.6 + 0.4 * std::sin(tau * 0.2 * t);
        lp1 += 0.02f * (nd(rng) - lp1); lp2 += 0.3f * (nd(rng) - lp2);
        const double hat = std::fmod(t, 0.25) < 0.03 ? 0.12 * (nd(rng)) * std::exp(-std::fmod(t, 0.25) * 90.0) : 0.0;
        const double atmo = 0.05 * lp1 * (1.0 + 2.0 * std::max(0.0, std::sin(tau * t / seconds)));
        double l = bass + mel * 0.8 + hat + atmo + 0.02 * lp2;
        double r = bass + mel * 0.6 + hat * 0.7 + atmo * 0.8 - 0.02 * lp2;
        if (!faulty) { l *= 0.51; r *= 0.51; }   // the clean one: about -23 LUFS
        if (faulty) {
            l *= 1.35; r *= 1.35;
            if (t > 9.0 && t < 9.04) { l = juce::jlimit(-1.0, 1.0, l * 6.0); r = juce::jlimit(-1.0, 1.0, r * 6.0); }   // clipping
            if (t > 14.0 && t < 15.2) { l = 0; r = 0; }                                                              // dropout
            if (t > 18.0 && t < 20.0) r = -l;                                                                           // polarity
        }
        b.setSample(0, i, (float)juce::jlimit(-1.0, 1.0, l));
        b.setSample(1, i, (float)juce::jlimit(-1.0, 1.0, r));
    }
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
    auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(fs).withNumChannels(2).withBitsPerSample(24));
    if (w) w->writeFromAudioSampleBuffer(b, 0, n);
}

static void shot(MainComponent& mc, const juce::File& dir, const juce::String& name) {
    // a first paint asks for the sharp spectrogram of the visible range; it is computed in the background
    mc.createComponentSnapshot(mc.getLocalBounds(), true, 1.0f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(1500);
    const auto img = mc.createComponentSnapshot(mc.getLocalBounds(), true, 2.0f);
    const juce::File f = dir.getChildFile(name + ".png");
    f.deleteFile();
    juce::PNGImageFormat png;
    if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
    std::printf("wrote %s\n", f.getFullPathName().toRawUTF8());
}

static juce::File dir;
int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File out = argc > 1 ? juce::File(juce::String(argv[1])) : juce::File::getCurrentWorkingDirectory().getChildFile("shots");
    out.createDirectory();
    dir = out;
    const juce::File tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("mark_snap");
    tmp.createDirectory();
    writeWav(tmp.getChildFile("Huber_Lena_Ex3.wav"), 48000, 32, true);
    writeWav(tmp.getChildFile("Bauer_Jonas_Ex3.wav"), 48000, 32, false);
    writeWav(tmp.getChildFile("Egger_Paul_Ex3.wav"), 44100, 32, false);

    {
        MainComponent mc(false);
        mc.setThemeMode(ThemeMode::Dark);
        mc.setVisible(true);
        mc.setSize(1280, 840);
        shot(mc, out, "01_start_dark");
        mc.setThemeMode(ThemeMode::Light);
        shot(mc, out, "01_start_light");
        mc.setThemeMode(ThemeMode::Dark);
        mc.addFiles({ tmp });   // the folder: MARK finds the three files in it
        mc.showPage(MainComponent::Page::Review);
        mc.library().waitForAll(60000);
        for (int i = 0; i < mc.library().size(); ++i) if (mc.library().at(i).file.getFileName().startsWith("Huber")) { mc.library().select(i); }
        mc.library().waitForAll(20000);
        // a hand-set marker with a note
        if (auto* it = mc.library().current()) {
            Marker m; m.id = it->nextMarkerId++; m.time = 24.5; m.text = "Atmo too quiet behind the dialogue"; m.status = Status::Warn;
            it->markers.push_back(m);
            Marker m2; m2.id = it->nextMarkerId++; m2.time = 3.2; m2.text = "Door Foley late, about two frames after the picture"; m2.status = Status::Warn;
            it->markers.push_back(m2);
            std::stable_sort(it->markers.begin(), it->markers.end(), [](const Marker& a, const Marker& b) { return a.time < b.time; });
        }
        mc.showPage(MainComponent::Page::Review);
        mc.seekTo(9.6);
        mc.viewer().setMode(Viewer::Mode::Xray);
        shot(mc, out, "02_review_xray_dark");
        mc.viewer().setMode(Viewer::Mode::Wave);
        shot(mc, out, "03_review_wave_dark");
        mc.viewer().setMode(Viewer::Mode::Xray);
        mc.viewer().zoomTime(4.0);
        mc.viewer().setColormap(1);
        shot(mc, out, "04_review_zoom_classic_dark");
        mc.viewer().showAll();
        mc.viewer().setColormap(0);
        mc.setThemeMode(ThemeMode::Light);
        shot(mc, out, "05_review_xray_light");
        mc.showPage(MainComponent::Page::Finish);
        shot(mc, out, "06_finish_light");
        mc.setThemeMode(ThemeMode::Dark);
        shot(mc, out, "07_finish_dark");
        mc.showPage(MainComponent::Page::Review);
        mc.showShortcuts(true);
        shot(mc, out, "08_shortcuts_dark");
        mc.showShortcuts(false);
        mc.setSize(1100, 700);
        shot(mc, out, "09_review_small_dark");
        if (auto* it = mc.library().current()) {
            std::printf("%s", reaperCsv(it->markers).c_str());
            juce::String err;
            exportItems({ it }, mc.library().presets()[0], 25.0, ExportWhat::Both, dir, err);
        }
        mc.setThemeMode(ThemeMode::System);
    }
    return 0;
}
