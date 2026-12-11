// Renders MARK's pages into PNG files (the build's visual check; also used for the screenshots before a release).
// Makes two test files: a clean stereo mix and one with typical student mistakes.
#include "../src/app/MainComponent.h"
#include "../src/app/SheetEditor.h"
#include "../src/app/Export.h"
#include "../src/app/Feedback.h"
#include "../src/app/History.h"
#include "../src/app/Recorder.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <random>
#include <cstdlib>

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

// a 5.1 test mix: dialogue-like centre, music L/R, atmo in the surrounds, an LFE hit every 2 s
// a 7.1 split mono set (Pro Tools names: L R C LFE Lss Rss Lsr Rsr), only the files with the given tags
static void write71Split(const juce::File& folder, const juce::String& name, std::initializer_list<const char*> only) {
    const double fs = 48000; const int n = (int)(fs * 20);
    static const char* tags[] = { "L", "R", "C", "LFE", "Lss", "Rss", "Lsr", "Rsr" };
    const double freq[] = { 220, 277, 180, 45, 330, 392, 440, 523 };
    const double tw = juce::MathConstants<double>::twoPi;
    juce::WavAudioFormat wav;
    for (int c = 0; c < 8; ++c) {
        bool want = false; for (auto* t : only) if (juce::String(t) == tags[c]) want = true;
        if (!want) continue;
        juce::AudioBuffer<float> b(1, n);
        for (int i = 0; i < n; ++i) {
            const double t = i / fs, env = 0.5 + 0.5 * std::sin(tw * 0.25 * t + c);
            b.setSample(0, i, (float)(0.12 * env * std::sin(tw * freq[c] * t)));
        }
        const juce::File f = folder.getChildFile(name + "." + tags[c] + ".wav");
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
        auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(fs).withNumChannels(1).withBitsPerSample(24));
        if (w) w->writeFromAudioSampleBuffer(b, 0, n);
    }
}

static void write51(const juce::File& folder, const juce::String& name, bool film, bool split, bool dropLs) {
    const double fs = 48000; const int n = (int)(fs * 24);
    juce::AudioBuffer<float> b(6, n);
    std::mt19937 rng(3); std::normal_distribution<float> nd(0.0f, 1.0f);
    float a1 = 0, a2 = 0;
    const double tw = juce::MathConstants<double>::twoPi;
    for (int i = 0; i < n; ++i) {
        const double t = i / fs;
        const double syl = std::max(0.0, std::sin(tw * 3.1 * t)) * (std::fmod(t, 4.0) < 2.6 ? 1.0 : 0.0);
        const double voice = 0.16 * syl * (std::sin(tw * 180 * t) + 0.5 * std::sin(tw * 360 * t) + 0.3 * std::sin(tw * 1450 * t) + 0.15 * std::sin(tw * 2900 * t));
        const double mus = 0.06 * (std::sin(tw * 220 * t) + std::sin(tw * 277 * t) + 0.5 * std::sin(tw * 3300 * t));
        a1 += 0.05f * (nd(rng) - a1); a2 += 0.05f * (nd(rng) - a2);
        const double hit = std::fmod(t, 2.0) < 0.4 ? 0.5 * std::exp(-std::fmod(t, 2.0) * 8) * std::sin(tw * 48 * t) : 0.0;
        const float L = (float)(mus + 0.04 * a1), R = (float)(mus * 0.9 + 0.04 * a2), C = (float)voice, LFE = (float)hit;
        const float Ls = (float)(0.05 * a1 + 0.01 * nd(rng)), Rs = (float)(0.05 * a2 + 0.01 * nd(rng));
        const float smpte[6] = { L, R, C, LFE, Ls, Rs }, filmO[6] = { L, C, R, Ls, Rs, LFE };
        for (int c = 0; c < 6; ++c) b.setSample(c, i, film ? filmO[c] : smpte[c]);
    }
    juce::WavAudioFormat wav;
    auto write = [&](const juce::File& f, int ch0, int nch) {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
        auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(fs).withNumChannels(nch).withBitsPerSample(24));
        juce::AudioBuffer<float> part(nch, n);
        for (int c = 0; c < nch; ++c) part.copyFrom(c, 0, b, ch0 + c, 0, n);
        if (w) w->writeFromAudioSampleBuffer(part, 0, n);
    };
    if (!split) { write(folder.getChildFile(name + ".wav"), 0, 6); return; }
    static const char* tags[] = { "L", "R", "C", "Lfe", "Ls", "Rs" };   // Pro Tools names, SMPTE slots
    for (int c = 0; c < 6; ++c) if (!(dropLs && c == 4)) write(folder.getChildFile(name + "." + tags[c] + ".wav"), c, 1);
}

// a stereo master with a BWF time stamp (01:00:00:00) and two clipped places
static void writeMaster(const juce::File& f) {
    const double fs = 48000; const int n = (int)(fs * 40);
    juce::AudioBuffer<float> b(2, n);
    std::mt19937 rng(9); std::normal_distribution<float> nd(0.0f, 1.0f);
    float a = 0;
    const double tw = juce::MathConstants<double>::twoPi;
    for (int i = 0; i < n; ++i) {
        const double t = i / fs;
        a += 0.03f * (nd(rng) - a);
        const double v = 0.12 * (std::sin(tw * 196 * t) + 0.6 * std::sin(tw * 293.7 * t)) * (0.6 + 0.4 * std::sin(tw * 0.25 * t)) + 0.05 * a
                       + (std::fmod(t, 1.0) < 0.05 ? 0.2 * nd(rng) : 0.0);
        float l = (float)v, r = (float)(v * 0.9 + 0.03 * a);
        if ((t > 17.2 && t < 17.23) || (t > 31.5 && t < 31.52)) { l = juce::jlimit(-1.0f, 1.0f, l * 12.0f); r = juce::jlimit(-1.0f, 1.0f, r * 12.0f); }
        b.setSample(0, i, l); b.setSample(1, i, r);
    }
    f.deleteFile();
    juce::WavAudioFormat wav;
    auto md = juce::WavAudioFormat::createBWAVMetadata("Feature R3 print master", "MARK test", "", juce::Time::getCurrentTime(), (juce::int64)(3600.0 * fs), "");
    std::unordered_map<juce::String, juce::String> mm;
    for (int k = 0; k < md.size(); ++k) mm[md.getAllKeys()[k]] = md.getAllValues()[k];
    std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
    auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions().withSampleRate(fs).withNumChannels(2).withBitsPerSample(24).withMetadataValues(mm));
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
// the sheet preview without a PDF writer (Linux): headless Chrome prints the page, pdftoppm makes pictures of it
static bool chromePreview(const juce::String& html, const SheetLayout&, std::vector<juce::Image>& pages) {
    const juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("mark_sheet_preview");
    dir.deleteRecursively(); dir.createDirectory();
    const juce::File h = dir.getChildFile("sheet.html"), pdf = dir.getChildFile("sheet.pdf");
    h.replaceWithText(html);
    const juce::String cmd = "google-chrome --headless --no-sandbox --disable-gpu --no-pdf-header-footer --print-to-pdf=\"" + pdf.getFullPathName() + "\" \""
                           + h.getFullPathName() + "\" >/dev/null 2>&1 && pdftoppm -r 108 -png \"" + pdf.getFullPathName() + "\" \"" + dir.getChildFile("p").getFullPathName() + "\"";
    if (std::system(cmd.toRawUTF8()) != 0) return false;
    juce::Array<juce::File> fs = dir.findChildFiles(juce::File::findFiles, false, "p-*.png");
    fs.sort();
    for (auto& f : fs) pages.push_back(juce::ImageFileFormat::loadFrom(f));
    return !pages.empty();
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    setSheetPreviewRendererForTests(chromePreview);
    // MARK starts in German: the shots show the German interface (MARK_LANG=en for the English one)
    loadLanguageTable();
    setLanguage(std::getenv("MARK_LANG") && juce::String(std::getenv("MARK_LANG")) == "en" ? Lang::En : Lang::De);
    const juce::File out = argc > 1 ? juce::File(juce::String(argv[1])) : juce::File::getCurrentWorkingDirectory().getChildFile("shots");
    out.createDirectory();
    dir = out;
    const juce::File tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("mark_snap");
    tmp.deleteRecursively();
    tmp.createDirectory();
    // like Moodle's "Download all submissions": one folder per student, plus the grading worksheet
    auto sub = [&](const char* folder, const char* file) { auto d = tmp.getChildFile(folder); d.createDirectory(); return d.getChildFile(file); };
    writeWav(sub("Lena Huber_106181_assignsubmission_file_", "Huber_Lena_Ex3.wav"), 48000, 32, true);
    writeWav(sub("Jonas Bauer_106182_assignsubmission_file_", "Bauer_Jonas_Ex3.wav"), 48000, 32, false);
    writeWav(sub("Paul Egger_106183_assignsubmission_file_", "Egger_Paul_Ex3.wav"), 44100, 32, false);
    tmp.getChildFile("Grades-Sound for Animation-Ex 3-106100.csv").replaceWithText(
        "\"Identifier\",\"Full name\",\"Email address\",\"Status\",\"Grade\",\"Maximum Grade\",\"Grade can be changed\",\"Last modified (submission)\",\"Last modified (grade)\",\"Feedback comments\"\n"
        "\"Participant 106181\",\"Lena Huber\",\"l.huber@example.org\",\"Submitted for grading\",\"\",\"5.00\",\"Yes\",\"Monday, 23 November 2026, 10:12 PM\",\"-\",\"\"\n"
        "\"Participant 106182\",\"Jonas Bauer\",\"j.bauer@example.org\",\"Submitted for grading\",\"\",\"5.00\",\"Yes\",\"Monday, 23 November 2026, 9:40 PM\",\"-\",\"\"\n"
        "\"Participant 106183\",\"Paul Egger\",\"p.egger@example.org\",\"Submitted for grading\",\"\",\"5.00\",\"Yes\",\"Tuesday, 24 November 2026, 1:02 AM\",\"-\",\"\"\n");
    spell::setTestWords({ "Mischnug", "Dialgo" });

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
        // the Grade tab: Bernd's decision, points and his feedback (with two typos for the spell check)
        if (auto* it = mc.library().current()) {
            it->input.points = { -1, 22, 21 };
            it->input.lateDays = 1;
            it->comment = "Schöne Idee mit der Tür am Anfang! Die Mischnug ist aber zu laut, und der Dialgo geht unter der Musik unter. "
                          "Bitte den Limiter auf -1 dBTP stellen und die Musik ab 00:18 um etwa 4 dB absenken.";
            it->qcChoice = (int)Verdict::ApprovedWithNotes;
            it->reviewed = true;
            mc.library().reviewChanged(*it);
        }
        for (int i = 0; i < mc.library().size(); ++i)
            if (mc.library().at(i).file.getFileName().startsWith("Bauer")) { auto& b = mc.library().at(i); b.reviewed = true; b.input.points = { -1, 27, 26 }; b.comment = "Sehr sauber gemischt, gut gemacht."; mc.library().reviewChanged(b); }
        // an earlier exercise of Huber (the history box at the top of the grading) and a voice note at her second marker
        for (int i = 0; i < mc.library().size(); ++i)
            if (mc.library().at(i).file.getFileName().startsWith("Huber")) {
                auto& h = mc.library().at(i);
                HistoryEntry e; e.exercise = "Sound for Animation-Ex 2"; e.date = "12.11.2026"; e.qc = "Freigegeben mit Anmerkungen"; e.result = "3 von 5"; e.percent = 60.0;
                e.issues.add("Lautheit (integriert)"); e.issues.add("True Peak");
                recordHistory(h, e);
                if (h.markers.size() > 1) {
                    const juce::File nf = mc.library().voiceNoteFile(h, h.markers[1].id);
                    std::vector<float> tone(24000);
                    for (size_t k = 0; k < tone.size(); ++k) tone[k] = 0.2f * (float)std::sin(k * 0.05);
                    writeVoiceWav(nf, tone, 24000.0);
                    h.markers[1].voiceNote = nf.getFullPathName().toStdString();
                    mc.library().reviewChanged(h);
                }
            }
        mc.refreshAllForTests();
        mc.showSideTab(1);
        shot(mc, out, "10_grade_dark");
        mc.setThemeMode(ThemeMode::Light);
        shot(mc, out, "11_grade_light");
        mc.setThemeMode(ThemeMode::Dark);
        mc.showPage(MainComponent::Page::Finish);
        shot(mc, out, "12_finish_moodle_dark");
        // the student's REAPER project next to the file (same name): its arrangement under the player
        {
            juce::File wav;
            for (int i = 0; i < mc.library().size(); ++i) if (mc.library().at(i).file.getFileName().startsWith("Huber")) { wav = mc.library().at(i).file; mc.library().select(i); }
            const juce::File rpp = wav.withFileExtension("rpp");
            // a session like a student's: colours, a folder, gains, fades and crossfades, FX, volume and pan envelopes
            juce::String t = "<REAPER_PROJECT 0.1 \"7.27/macOS-arm64\" 1733650000\n  RENDER_RANGE 0 4 34 18 1000\n  PROJOFFS 0 0 0\n  MARKER 1 6 Tuer 0 0 1\n";
            const char* names[] = { "DX", "Foley", "Atmo", "Musik", "FX" };
            const char* colours[] = { "16777471", "16809984", "33521664", "16744576", "26214655" };
            for (int k = 0; k < 5; ++k) {
                t << "  <TRACK\n    NAME " << names[k] << "\n    PEAKCOL " << colours[k] << "\n";
                if (k == 0) t << "    TRACKHEIGHT 90 0 0 0 0 0 0\n";   // dialogue taller, as set in REAPER
                if (k == 0) t << "    <FXCHAIN\n      BYPASS 0 0 0\n      <VST \"VST: ReaEQ (Cockos)\" reaeq 0\n      >\n      BYPASS 0 0 0\n      <VST \"VST: ReaComp (Cockos)\" reacomp 0\n      >\n    >\n";
                if (k == 3) t << "    MUTESOLO 0 0 0\n    <VOLENV2\n      ACT 1 -1\n      VIS 1 1 1\n      PT 0 1 0\n      PT 8 1 0\n      PT 11 0.25 0\n      PT 20 0.25 0\n      PT 24 1 0\n    >\n";
                if (k == 4) t << "    <PANENV2\n      ACT 1 -1\n      PT 0 0 0\n      PT 15 0.8 2\n      PT 30 -0.8 0\n    >\n";
                for (int n = 0; n < 4; ++n) {
                    // Atmo: long items that overlap with a crossfade
                    const double pos = k == 2 ? 4.0 + n * 12.0 : 4.0 + k * 1.3 + n * 7.5, len = k == 2 ? 14.0 : 3.0 + n;
                    t << "    <ITEM\n      POSITION " << pos << "\n      LENGTH " << len << "\n";
                    t << "      FADEIN 1 " << (k == 2 && n > 0 ? "2" : "0.3") << " 0 1 0 0 0\n      FADEOUT 1 " << (k == 2 ? "2" : "0.5") << " 0 1 0 0 0\n";
                    t << "      VOLPAN " << (k == 1 && n == 1 ? "0.5" : k == 0 && n == 2 ? "1.41" : "1") << " 0 " << (k == 4 && n == 3 ? "-1" : "1") << " -1\n";
                    t << "      NAME \"" << names[k] << "_" << (n + 1) << "\"\n";
                    if (k == 0) t << "      CHANMODE 2\n";   // dialogue: mono downmix (one lane), the rest stereo (two lanes)
                    t << "      <SOURCE WAVE\n        FILE \"" << wav.getFileName() << "\"\n      >\n";   // the audio next to the project: the waveform in the item
                    if (k == 1 && n == 0) t << "      <TAKEFX\n        <VST \"VST3: Pro-Q 3 (FabFilter)\" x\n        >\n      >\n";
                    t << "    >\n";
                }
                t << "  >\n";
            }
            t << ">\n";
            rpp.replaceWithText(t);
            mc.addFiles({ rpp });
            mc.refreshAllForTests();
            mc.showPage(MainComponent::Page::Review);
            mc.seekTo(9.6);
            // the volume and pan envelopes of all tracks (V and P with no track selected)
            mc.keyPressed(juce::KeyPress('v', {}, 'v'));
            mc.keyPressed(juce::KeyPress('p', {}, 'p'));
            // a finding ignored: out of the list, shown again under "1 ignored"
            if (auto* it = mc.library().current(); it && !it->checks.empty()) {
                for (auto& c : it->checks) if (c.status == Status::Warn || c.status == Status::Fail) { const auto id = c.id; mc.library().setCheckIgnored(*it, id, true); break; }
                std::printf("ignored: %d, left: %d\n", (int)it->ignoredList.size(), (int)it->checks.size());
            }
            shot(mc, out, "26_reaper_project_dark");
            // vertical zoom: tall tracks show the waveforms and envelopes in detail
            mc.trackZoomForTests(4);
            shot(mc, out, "26_reaper_project_tall");
            mc.trackZoomForTests(-4);
            mc.setThemeMode(ThemeMode::Light);
            shot(mc, out, "26_reaper_project_light");
            mc.setThemeMode(ThemeMode::Dark);
            // reset: a reviewed file goes back to MARK's suggestion
            for (int i = 0; i < mc.library().size(); ++i) {
                auto& it = mc.library().at(i);
                if (!it.file.getFileName().startsWith("Bauer")) continue;
                const bool before = it.reviewed;
                const double pts = it.result.exercisePoints;
                // (the reset is checked on Bauer, then his review is put back for the later shots)
                const auto input = it.input; const auto comment = it.comment; const int qc = it.qcChoice; const bool rev = it.reviewed;
                mc.library().resetReview(it, false);
                std::printf("reset: reviewed %d -> %d, comment %s, points %.1f -> suggestion %.1f\n", (int)before, (int)it.reviewed, it.comment.empty() ? "cleared" : "KEPT", pts, it.result.exercisePoints);
                it.input = input; it.comment = comment; it.qcChoice = qc; it.reviewed = rev;
                mc.library().computeResultForTests(it);
            }
            if (auto* it = mc.library().current()) std::printf("rpp: %s, %d tracks, render start %.1f s\n", it->rppFile.getFileName().toRawUTF8(), it->rpp ? (int)it->rpp->tracks.size() : -1, it->rpp ? it->rpp->renderStart : -1.0);
        }
        mc.showPage(MainComponent::Page::Review);
        mc.setSize(1100, 700);
        shot(mc, out, "09_review_small_dark");
        mc.showSideTab(0);
        mc.setSize(1280, 840);
        // the Moodle export and the settings
        {
            FeedbackInfo info; info.lang = "de"; info.teacher = "Bernd"; info.course = "Sound for Animation, WS 2026";
            const auto r = exportForMoodle(mc.library(), info, out);
            std::printf("moodle export: %s, %d sheets, %d graded, worksheet %d\n", r.folder.getFileName().toRawUTF8(), r.students, r.graded, (int)r.worksheetWritten);
            for (int i = 0; i < mc.library().size(); ++i) if (mc.library().at(i).file.getFileName().startsWith("Huber"))
                out.getChildFile("feedback_Huber.html").replaceWithText(feedbackHtml(mc.library().at(i), mc.library().presets()[0], info));
        }
        // 5.1: interleaved in film order (Pro Tools film path) and a split mono set with Ls missing
        {
            const juce::File s51 = tmp.getChildFile("surround");
            s51.createDirectory();
            write51(s51, "Short_Film_Mix51_PT_film", true, false, false);
            write51(s51, "Short_Film_Mix51", false, true, true);
            mc.addFiles({ s51 });
            mc.library().waitForAll(60000);
            for (int i = 0; i < (int)mc.library().presets().size(); ++i) if (mc.library().presets()[(size_t)i].channels == 6) mc.library().setPreset(i);
            for (int i = 0; i < mc.library().size(); ++i)
                if (mc.library().at(i).file.getFileName().startsWith("Short_Film_Mix51_PT")) mc.library().select(i);
            mc.library().waitForAll(20000);
            mc.refreshAllForTests();
            mc.showPage(MainComponent::Page::Review);
            mc.showSideTab(0);
            mc.viewer().setMode(Viewer::Mode::Xray);
            shot(mc, out, "14_review_51_interleaved");
            for (int i = 0; i < mc.library().size(); ++i)
                if (mc.library().at(i).file.getFileName().startsWith("Short_Film_Mix51.")) mc.library().select(i);
            mc.library().waitForAll(20000);
            mc.refreshAllForTests();
            mc.viewer().setMode(Viewer::Mode::Wave);
            shot(mc, out, "15_review_51_split");
            // 7.1 split mono in two drops: first L R C LFE Lss Rss, then the rear pair joins the set
            {
                const juce::File s71 = tmp.getChildFile("surround71");
                s71.createDirectory();
                write71Split(s71, "Trailer_Mix71", { "L", "R", "C", "LFE", "Lss", "Rss" });
                juce::Array<juce::File> first;
                for (auto* t : { "L", "R", "C", "LFE", "Lss", "Rss" }) first.add(s71.getChildFile("Trailer_Mix71."_u + t + ".wav"));
                mc.addFiles(first);
                mc.library().waitForAll(60000);
                write71Split(s71, "Trailer_Mix71", { "Lsr", "Rsr" });
                mc.addFiles({ s71.getChildFile("Trailer_Mix71.Lsr.wav"), s71.getChildFile("Trailer_Mix71.Rsr.wav") });
                mc.library().waitForAll(60000);
                int sets = 0, ch = 0;
                for (int i = 0; i < mc.library().size(); ++i)
                    if (mc.library().at(i).file.getFileName().startsWith("Trailer_Mix71")) { ++sets; ch = mc.library().at(i).parts.size(); mc.library().select(i); }
                std::printf("7.1 split in two drops: %d entr%s, %d channels\n", sets, sets == 1 ? "y" : "ies", ch);
                if (sets != 1 || ch != 8) { std::printf("FAIL: the rear pair did not join the 7.1 set\n"); return 1; }
                mc.library().waitForAll(20000);
                mc.refreshAllForTests();
                mc.viewer().setMode(Viewer::Mode::Wave);
                shot(mc, out, "15b_review_71_split");
                // a lone left file: reported as a stereo set with R missing; R in a later drop completes it
                write71Split(s71, "Promo_ST", { "L" });
                mc.addFiles({ s71.getChildFile("Promo_ST.L.wav") });
                mc.library().waitForAll(60000);
                write71Split(s71, "Promo_ST", { "R" });
                mc.addFiles({ s71.getChildFile("Promo_ST.R.wav") });
                mc.library().waitForAll(60000);
                int st = 0, stc = 0;
                for (int i = 0; i < mc.library().size(); ++i)
                    if (mc.library().at(i).file.getFileName().startsWith("Promo_ST")) { ++st; stc = mc.library().at(i).parts.size(); }
                std::printf("stereo split in two drops: %d entr%s, %d parts\n", st, st == 1 ? "y" : "ies", stc);
                if (st != 1 || stc != 2) { std::printf("FAIL: R did not join L\n"); return 1; }
                // take them out again (the shots after this expect the earlier list)
                std::vector<int> rm;
                for (int i = 0; i < mc.library().size(); ++i)
                    if (mc.library().at(i).file.getFileName().startsWith("Trailer_Mix71") || mc.library().at(i).file.getFileName().startsWith("Promo_ST")) rm.push_back(i);
                mc.library().remove(rm);
            }
            // Dolby E 5.1+2, programme 1 (5.1), in the X-ray view. No Dolby E encoder here: the test 5.1 audio stands in
            // for the decoded programme (the decoding itself is tested in mark_media_tests with FFmpeg's test stream)
            decodeHookForTests = [](Audio& a, juce::String& format, const juce::File& f) {
                if (!f.getFileName().startsWith("TV_Ep104")) return;
                auto& d = a.dolbyE;
                d.decoded = true; d.config = "5.1+2"; d.programmes = { "5.1", "Stereo" }; d.programme = 0;
                d.pair = 0; d.bits = 20; d.frameRate = 25.0; d.frames = (int)(a.length() / 1920);
                a.detectedOrder = 1;
                format = "WAV · PCM 48 kHz 24 bit · 2 ch · Dolby E 5.1+2 · programme 5.1"_u;
            };
            write51(s51, "TV_Ep104_DolbyE_MASTER", false, false, false);
            mc.addFiles({ s51.getChildFile("TV_Ep104_DolbyE_MASTER.wav") });
            mc.library().waitForAll(60000);
            for (int i = 0; i < mc.library().size(); ++i)
                if (mc.library().at(i).file.getFileName().startsWith("TV_Ep104")) mc.library().select(i);
            mc.library().waitForAll(20000);
            mc.refreshAllForTests();
            mc.viewer().setMode(Viewer::Mode::Xray);
            mc.refreshAllForTests();
            mc.seekTo(9.0);
            mc.metersForTests().setForTests({ -12.0f, -11.0f, -9.0f, -21.0f, -24.0f, -23.0f });
            mc.resized();
            shot(mc, out, "22_dolbyE_51_xray");
            decodeHookForTests = nullptr;
            for (int i = 0; i < mc.library().size(); ++i) {
                auto& it = mc.library().at(i);
                if (it.report.channels != 6) continue;
                std::printf("%s: %s\n", it.displayName().toRawUTF8(), it.format.toRawUTF8());
                for (auto& c : it.checks) std::printf("   %-16s %-40s %d\n", c.label.c_str(), c.value.c_str(), (int)c.status);
            }
        }
        // batch renaming: the preview with a few rules (nothing is renamed here)
        {
            mc.showRename({});
            if (auto* w = mc.renameWindowForTests()) {
                using RT = RenameRule::Type;
                RenameRule cut; cut.type = RT::TrimEnd; cut.count = 4;
                RenameRule sch; sch.type = RT::Schema; sch.text = "{last}_{first}_Exercise3_{date}";
                RenameRule num; num.type = RT::Number; num.count = 1; num.digits = 2; num.text = "_";
                w->view().setRulesForTests({ cut, sch, num });
                juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
                auto* c = w->getContentComponent();
                const auto img = c->createComponentSnapshot(c->getLocalBounds(), true, 2.0f);
                juce::PNGImageFormat png;
                const juce::File f = out.getChildFile("24_rename.png");
                f.deleteFile();
                if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
                w->setVisible(false);
            }
        }
        mc.openSettings(0);
        for (int pg = 0; pg < 6; ++pg) {   // 5: Texts
            mc.openSettings(pg);
            if (auto* w = mc.settingsWindowForTests()) {
                juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
                auto* c = w->getContentComponent();
                const auto img = c->createComponentSnapshot(c->getLocalBounds(), true, 2.0f);
                juce::PNGImageFormat png;
                const juce::File f = out.getChildFile("13_settings_" + juce::String(pg) + ".png");
                f.deleteFile();
                if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
            }
        }
        // Sheets with an own template: logo, header text, colours, grade and QC result side by side
        {
            SheetTemplates tp = loadSheetTemplates();
            SheetLayout l = defaultSheetLayout(SheetKind::Feedback);
            l.name = "Class sheet";
            const juce::File logo = juce::File(MARK_SOURCE_DIR).getChildFile("resources/dm_logo.png");
            l.logoPath = logo.getFullPathName(); l.logoAlign = 0; l.logoHeightMm = 10.0;
            l.headerText = "{course}\n{teacher}";
            l.colAccent = "#3d7fb8"; l.colPass = "#2f7a43";
            l.fontHeading = "Red Hat Mono"; l.sizeTitle = 20.0;
            for (auto& bk : l.blocks) {
                if (bk.id == "header") bk.on = true;
                if (bk.id == "status") bk.width = BlockWidth::Third;
                if (bk.id == "result") bk.width = BlockWidth::TwoThirds;
                if (bk.id == "comment") { bk.title = "Mein Feedback"; bk.colFill = "#eef5fb"; }
                if (bk.id == "reaper") bk.on = false;
            }
            // the status next to the grade: move "result" right behind "status"
            tp.layouts.push_back(l);
            tp.activeFeedback = l.name;
            saveSheetTemplates(tp);
            mc.openSettings(0);
            sheetEditorStartBlockForTests() = 4;   // the comment block open in the block editor
            mc.openSettings(4);
            if (auto* w = mc.settingsWindowForTests()) {
                juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
                auto* c = w->getContentComponent();
                auto snap = [&](const char* name) {
                    const auto img = c->createComponentSnapshot(c->getLocalBounds(), true, 2.0f);
                    juce::PNGImageFormat png;
                    const juce::File f = out.getChildFile(name);
                    f.deleteFile();
                    if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
                };
                snap("13_settings_4_class.png");
                // the lower half of the controls (colours, logo, page)
                std::function<juce::Viewport*(juce::Component*)> firstViewport = [&](juce::Component* x) -> juce::Viewport* {
                    if (auto* v = dynamic_cast<juce::Viewport*>(x)) return v;
                    for (auto* ch : x->getChildren()) if (auto* v = firstViewport(ch)) return v;
                    return nullptr;
                };
                if (auto* v = firstViewport(c)) { v->setViewPosition(0, 100000); juce::MessageManager::getInstance()->runDispatchLoopUntil(100); }
                snap("13_settings_4_lower.png");
                if (auto* v = firstViewport(c)) { v->setViewPosition(0, 620); juce::MessageManager::getInstance()->runDispatchLoopUntil(100); }
                snap("13_settings_4_block.png");
                // the presets page scrolled to the grading (points, grading presets)
                mc.openSettings(3);
                juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
                if (auto* w3 = mc.settingsWindowForTests()) {
                    auto* c3 = w3->getContentComponent();
                    // the form's viewport: the one with the tallest content
                    std::function<juce::Viewport*(juce::Component*)> lastViewport = [&](juce::Component* x) -> juce::Viewport* {
                        juce::Viewport* best = dynamic_cast<juce::Viewport*>(x);
                        for (auto* ch : x->getChildren())
                            if (auto* v = lastViewport(ch); v && v->getViewedComponent() && (!best || !best->getViewedComponent() || v->getViewedComponent()->getHeight() > best->getViewedComponent()->getHeight())) best = v;
                        return best;
                    };
                    if (auto* v = lastViewport(c3)) { v->setViewPosition(0, 1180); juce::MessageManager::getInstance()->runDispatchLoopUntil(100); }
                    const auto img = c3->createComponentSnapshot(c3->getLocalBounds(), true, 2.0f);
                    juce::PNGImageFormat png;
                    const juce::File f = out.getChildFile("13_settings_3_grading.png");
                    f.deleteFile();
                    if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
                    // the criteria with their help text, at the bottom of the page
                    if (auto* v = lastViewport(c3)) {
                        v->setViewPosition(0, 100000); juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
                        const auto img2 = c3->createComponentSnapshot(c3->getLocalBounds(), true, 2.0f);
                        const juce::File f2 = out.getChildFile("13_settings_3_criteria.png");
                        f2.deleteFile();
                        if (auto os = f2.createOutputStream()) png.writeImageToStream(img2, *os);
                    }
                }
                mc.openSettings(4);
            }
            // the sheet files themselves (Linux: HTML; the PDF comes from the Mac build)
            if (auto* it = mc.library().current()) {
                FeedbackInfo info; info.lang = "de"; info.teacher = "Bernd"; info.course = "Sound for Animation, WS 2026";
                const Item sample = sampleItemForSheets(false);
                out.getChildFile("sheet_feedback_class.html").replaceWithText(feedbackHtml(sample, mc.library().presets()[0], info, &l));
                const SheetLayout rep = defaultSheetLayout(SheetKind::Report);
                out.getChildFile("sheet_report_standard.html").replaceWithText(reportHtml(sampleItemForSheets(true), mc.library().presets()[0], 25.0, &rep));
                (void)it;
            }
        }
        if (auto* it = mc.library().current()) {
            std::printf("%s", reaperCsv(it->markers).c_str());
            juce::String err;
            exportItems({ it }, mc.library().presets()[0], 25.0, ExportWhat::Both, dir, err);
        }
        mc.setThemeMode(ThemeMode::System);
    }
    // Studio QC mode in its own window: masters (BWF start 01:00:00:00) and the 5.1 deliveries
    {
        MainComponent mc(false);
        mc.setThemeMode(ThemeMode::Dark);
        mc.setVisible(true);
        mc.setSize(1280, 840);
        mc.setStudioMode(true);
        mc.showPage(MainComponent::Page::Start);
        shot(mc, out, "16_studio_start");
        const juce::File st = tmp.getChildFile("masters");
        st.createDirectory();
        writeMaster(st.getChildFile("Feature_R3_PrintMaster_ST.wav"));
        mc.addFiles({ st, tmp.getChildFile("surround") });
        mc.library().waitForAll(60000);
        for (int i = 0; i < (int)mc.library().presets().size(); ++i) if (mc.library().presets()[(size_t)i].name.rfind("Film mix", 0) == 0) mc.library().setPreset(i);
        for (int i = 0; i < mc.library().size(); ++i) if (mc.library().at(i).file.getFileName().startsWith("Feature")) mc.library().select(i);
        mc.library().waitForAll(20000);
        mc.refreshAllForTests();
        mc.showPage(MainComponent::Page::Review);
        mc.seekTo(17.2);
        shot(mc, out, "17_studio_review");
        mc.showPage(MainComponent::Page::Finish);
        shot(mc, out, "18_studio_finish");
        if (auto* it = mc.library().current()) {
            std::printf("master TC start %.3f s\n%s", it->tcStart, qcListCsv(*it, 25.0).toRawUTF8());
            std::printf("%s", reaperCsv(it->markers, it->tcStart).c_str());
            out.getChildFile("Feature_R3_QC.csv").replaceWithText(qcListCsv(*it, 25.0));
        }
        // the picture reference: two clips with source timecode, one without (appended), a gap between
        {
            const juce::File v = tmp.getChildFile("picture"); v.createDirectory();
            const juce::String ff = "ffmpeg -hide_banner -loglevel error -y -f lavfi -i ";
            const int rc = std::system((ff + "testsrc2=size=1280x720:rate=25 -t 4 -timecode 01:00:02:00 -c:v mpeg4 -q:v 4 '" + v.getChildFile("R3_reel_A.mov").getFullPathName() + "'").toRawUTF8())
                         | std::system((ff + "testsrc=size=1280x720:rate=25 -t 6 -timecode 01:00:12:00 -c:v mpeg4 -q:v 4 '" + v.getChildFile("R3_reel_B.mov").getFullPathName() + "'").toRawUTF8())
                         | std::system((ff + "smptebars=size=1280x720:rate=25 -t 3 -c:v mpeg4 -q:v 4 '" + v.getChildFile("R3_insert_no_tc.mp4").getFullPathName() + "'").toRawUTF8());
            if (rc == 0) {
                mc.showPicture(true);
                if (auto* w = mc.pictureWindowForTests()) {
                    auto& pv = w->view();
                    pv.addFiles({ v.getChildFile("R3_reel_A.mov").getFullPathName(), v.getChildFile("R3_reel_B.mov").getFullPathName(), v.getChildFile("R3_insert_no_tc.mp4").getFullPathName() });
                    if (auto* it = mc.library().current(); it && it->reel && !it->reel->clips.empty()) it->reel->clips[0].locked = true;
                    for (double t : { 3.0, 9.0, 14.0 }) {
                        mc.seekTo(t);
                        pv.renderNowForTests(t);
                        juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
                        auto* c = w->getContentComponent();
                        const auto img = c->createComponentSnapshot(c->getLocalBounds(), true, 1.5f);
                        juce::PNGImageFormat png;
                        const juce::File f = out.getChildFile("20_picture_" + juce::String((int)t) + "s.png");
                        f.deleteFile();
                        if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
                    }
                    // the offset row at the smallest window size: nothing may overlap
                    {
                        const auto keep = w->getBounds();
                        w->setSize(780, 520);
                        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
                        auto* c = w->getContentComponent();
                        const auto img = c->createComponentSnapshot(c->getLocalBounds(), true, 2.0f);
                        juce::PNGImageFormat png;
                        const juce::File f = out.getChildFile("20_picture_narrow.png");
                        f.deleteFile();
                        if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
                        w->setBounds(keep);
                    }
                    // two tracks: the insert on V2 over reel A, zoomed in; the top track must win
                    if (auto* it = mc.library().current(); it && it->reel) {
                        for (auto& c : it->reel->clips) if (c.file.getFileName().contains("insert")) { c.track = 1; c.at = 3.0; }
                        pv.onReelChanged();
                        pv.setReel(it->reel, it->report.durationSec, it->tcStart, 25.0);
                        const int top = it->reel->clipAt(3.5);
                        std::printf("tracks: %d, seen at 3.5 s: %s\n", it->reel->tracks(), top >= 0 ? it->reel->clips[(size_t)top].file.getFileName().toRawUTF8() : "black");
                        mc.seekTo(3.5);
                        pv.setViewForTests(1.0, 6.0);
                        pv.renderNowForTests(3.5);
                        juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
                        auto* c = w->getContentComponent();
                        const auto img = c->createComponentSnapshot(c->getLocalBounds(), true, 1.5f);
                        juce::PNGImageFormat png;
                        const juce::File f = out.getChildFile("20_picture_tracks.png");
                        f.deleteFile();
                        if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
                        pv.setViewForTests(0.0, 0.0);
                    }
                    if (auto* it = mc.library().current(); it && it->reel)
                        for (auto& c : it->reel->clips) std::printf("clip %s at %.2f s, %.2f s long, tc %s%s\n", c.file.getFileName().toRawUTF8(), c.at, c.info.duration, c.info.tcString.c_str(), c.byTimecode ? " (by timecode)" : "");
                }
                // studio QC with picture and the engineer's own notes, for the overview picture
                if (auto* it = mc.library().current()) {
                    struct N { double t; const char* text; Status st; };
                    for (const N& n : { N { 3.4, "Dialog pop on \"Hallo\", fix in the DX stem", Status::Fail },
                                        N { 8.2, "Ambience gap after the cut, fill the room tone", Status::Warn },
                                        N { 13.0, "Door slam 2 frames late against picture", Status::Warn },
                                        N { 24.5, "Music too loud under the line, -3 dB", Status::Info } }) {
                        Marker m; m.id = it->nextMarkerId++; m.time = n.t; m.text = n.text; m.status = n.st;
                        it->markers.push_back(m);
                    }
                    std::stable_sort(it->markers.begin(), it->markers.end(), [](const Marker& a, const Marker& b) { return a.time < b.time; });
                    mc.library().reviewChanged(*it);
                    mc.refreshAllForTests();
                    mc.showPage(MainComponent::Page::Review);
                    mc.seekTo(13.0);
                    shot(mc, out, "21_studio_audio");
                    if (auto* w = mc.pictureWindowForTests()) {
                        w->view().renderNowForTests(13.0);
                        juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
                        auto* c = w->getContentComponent();
                        const auto img = c->createComponentSnapshot(c->getLocalBounds(), true, 2.0f);
                        juce::PNGImageFormat png;
                        const juce::File f = out.getChildFile("21_studio_picture.png");
                        f.deleteFile();
                        if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
                    }
                }
                mc.showPicture(false);
            } else std::printf("no ffmpeg command: picture snapshots skipped\n");
        }
        // M&E: first the model download, then a result (no models here: the result is set by hand,
        // the search itself is tested in mark_speech_tests with the real models)
        {
            writeMaster(st.getChildFile("Feature_R3_ME_ST.wav"));
            mc.addFiles({ st.getChildFile("Feature_R3_ME_ST.wav") });
            mc.library().waitForAll(60000);
            int mePreset = -1;
            for (int i = 0; i < (int)mc.library().presets().size(); ++i) if (mc.library().presets()[(size_t)i].meCheck) mePreset = i;
            for (int i = 0; i < mc.library().size(); ++i) if (mc.library().at(i).file.getFileName().startsWith("Feature_R3_ME")) mc.library().select(i);
            mc.library().waitForAll(20000);
            mc.library().setPreset(mePreset);
            mc.refreshAllForTests();
            mc.showPage(MainComponent::Page::Review);
            mc.viewer().setMode(Viewer::Mode::Wave);
            mc.refreshAllForTests();
            shot(mc, out, "23_me_models");
            if (auto* it = mc.library().current()) {
                MeResult r; r.done = true; r.regions = 9; r.voiceSeconds = 14.2;
                SpeechHit a; a.kind = SpeechHit::Kind::Words; a.t0 = 12.4; a.t1 = 14.1; a.text = "Komm schon, mach die T\xc3\xbcr auf!"; a.words = 6; a.confidence = 0.86; a.language = "de";
                SpeechHit b; b.kind = SpeechHit::Kind::Walla; b.t0 = 20.0; b.t1 = 24.0;
                SpeechHit c; c.kind = SpeechHit::Kind::Singing; c.t0 = 30.0; c.t1 = 36.0;
                SpeechHit d; d.kind = SpeechHit::Kind::Words; d.t0 = 37.2; d.t1 = 38.0; d.text = "Hey, wait!"; d.words = 2; d.confidence = 0.71; d.language = "en";
                r.hits = { a, b, c, d };
                it->report.me = r;
                mc.library().setPreset(mePreset);
                mc.refreshAllForTests();
                mc.seekTo(12.4);
                mc.metersForTests().setForTests({ -9.5f, -7.0f });
                mc.resized();
                shot(mc, out, "23_me_results");
                // music cut and speech check (results set by hand: the analysis is tested in mark_core_tests,
                // the language model only runs with its model in the build check)
                {
                    const auto before = mc.library().presets();
                    const int beforeIdx = mc.library().presetIndex();
                    auto ps = before;
                    Preset x = ps[(size_t)mc.library().quickIndex()];
                    x.quick = false; x.name = "Musik und Sprache (Test)"; x.musicCheck = true; x.senseCheck = true; x.channels = 2;
                    ps.push_back(x);
                    MusicResult mr; mr.done = true; mr.rhythmic = true; mr.bpm = 118.0; mr.confidence = 0.8; mr.loopShiftMs = 92.0;
                    MusicHit j; j.kind = MusicHit::Kind::BeatJump; j.time = 16.3; j.value = -126.0; j.share = -0.25; j.accuracyMs = 4.0;   // 126 ms of a 508 ms beat at 118 BPM
                    MusicHit lb; lb.kind = MusicHit::Kind::LoopBeat; lb.time = it->report.durationSec - 1.0; lb.value = 92.0; lb.share = 0.18; lb.accuracyMs = 4.0;
                    mr.hits = { j, lb };
                    it->report.music = mr;
                    SenseResult sr; sr.done = true;
                    SenseHit s1; s1.t0 = 4.2; s1.t1 = 6.0; s1.text = "Ich habe dem Hund gestern gesehen."; s1.language = "de"; s1.verdict = SenseHit::Verdict::Grammar; s1.reason = "Akkusativ: den Hund"; s1.confidence = 0.88;
                    SenseHit s2; s2.t0 = 8.0; s2.t1 = 9.5; s2.text = "Wir gehen morgen ins Kino."; s2.language = "de"; s2.confidence = 0.92;
                    SenseHit s3; s3.t0 = 27.5; s3.t1 = 29.4; s3.text = "The door was open because it was closed."; s3.language = "en"; s3.verdict = SenseHit::Verdict::Nonsense; s3.reason = "contradiction: open because closed"; s3.confidence = 0.81;
                    sr.sentences = { s1, s2, s3 };
                    it->report.sense = sr;
                    mc.library().setPresets(ps, (int)ps.size() - 1);
                    mc.refreshAllForTests();
                    mc.seekTo(16.3);
                    mc.resized();
                    shot(mc, out, "24_music_speech");
                    mc.setFocus(true);   // Ctrl 0: waveform, markers, grading only
                    shot(mc, out, "28_focus");
                    mc.setFocus(false);
                    // folded: the file list and the findings as strips; then the markers zoomed over the window (Z)
                    mc.foldForTests(0); mc.foldForTests(5); mc.foldForTests(1);
                    shot(mc, out, "29_folded");
                    mc.foldForTests(0); mc.foldForTests(5); mc.foldForTests(1);
                    mc.zoomForTests(4);
                    shot(mc, out, "30_zoom_markers");
                    mc.zoomForTests(4);
                    mc.zoomForTests(2);
                    shot(mc, out, "31_zoom_waveform");
                    mc.zoomForTests(2);
                    int music = 0, sense = 0;
                    for (auto& m : it->markers) { if (m.check == "music") ++music; if (m.check == "sense") ++sense; }
                    std::printf("music and speech: %d music markers, %d speech markers\n", music, sense);
                    if (music != 2 || sense != 2) return 1;
                    mc.library().setPresets(before, beforeIdx);
                    mc.refreshAllForTests();
                }
                // switching the language while MARK runs: everything on screen, the findings and the markers change
                const Lang before = language();
                mc.setAppLanguage(before == Lang::De ? Lang::En : Lang::De);
                juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
                mc.resized();
                shot(mc, out, "25_language_switched");
                bool ok = true;
                if (auto* it = mc.library().current())
                    for (auto& c : it->checks)
                        if (c.id == "rate" && juce::String::fromUTF8(c.label.c_str()) != (language() == Lang::De ? juce::String::fromUTF8("Abtastrate") : juce::String("Sample rate"))) ok = false;
                std::printf("language switch: %s\n", ok ? "checks relabelled" : "FAIL: checks keep the old language");
                if (!ok) return 1;
                mc.setAppLanguage(before);
                juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
            }
        }
        for (int pg : { 0, 3, 4 }) {
            mc.openSettings(pg);
            if (auto* w = mc.settingsWindowForTests()) {
                juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
                auto* c = w->getContentComponent();
                const auto img = c->createComponentSnapshot(c->getLocalBounds(), true, 2.0f);
                juce::PNGImageFormat png;
                const juce::File f = out.getChildFile("19_studio_settings_" + juce::String(pg) + ".png");
                f.deleteFile();
                if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
            }
        }
        mc.setStudioMode(false);
    // finishing: the export window, then "Finish the review" empties the list and deletes the temporary files
    {
        const juce::File tmp = appDataFolder().getChildFile("Sessions").getChildFile("Uebung3_Abgaben");
        tmp.createDirectory();
        juce::MemoryBlock mb(3 * 1024 * 1024, true);
        tmp.getChildFile("Huber_Lena_Mix.wav").replaceWithData(mb.getData(), mb.getSize());
        auto alertShot = [&out](const juce::String& name) -> juce::AlertWindow* {
            juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
            for (int i = juce::TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
                if (auto* a = dynamic_cast<juce::AlertWindow*>(juce::TopLevelWindow::getTopLevelWindow(i))) {
                    const auto img = a->createComponentSnapshot(a->getLocalBounds(), true, 2.0f);
                    juce::PNGImageFormat png;
                    const juce::File f = out.getChildFile(name + ".png");
                    f.deleteFile();
                    if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
                    return a;
                }
            return nullptr;
        };
        const int before = mc.library().size();
        mc.showExportDone(TF("Moodle export: {1} feedback sheets", before) + TF(", worksheet with {1} grades", before), juce::File::getSpecialLocation(juce::File::tempDirectory));
        if (auto* a = alertShot("26_export_done")) a->exitModalState(0);
        mc.finishReview();
        if (auto* a = alertShot("27_finish_review")) a->exitModalState(1);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
        std::printf("finish: list %d -> %d, temporary files %s\n", before, mc.library().size(), tmp.exists() ? "STILL THERE (FAIL)" : "deleted");
        if (tmp.exists() || mc.library().size() != 0) return 1;
        // Start: the quick selection with the standard "None" (the loudness is not evaluated)
        {
            auto ps = mc.library().presets();
            const int q = mc.library().quickIndex();
            for (const char* id : { "lufs", "lra", "stmax" }) ps[(size_t)q].disabledChecks.push_back(id);
            mc.library().setPresets(ps, q);
            mc.library().setPreset(mc.library().quickIndex());
            mc.refreshAllForTests();
            mc.showPage(MainComponent::Page::Start);
            shot(mc, out, "32_start_none");
        }
        // the sync check on real files (only when MARK_TEST_VIDEO names a folder with t.mov and a late WAV; not in the CI)
        if (const juce::File dir(juce::SystemStats::getEnvironmentVariable("MARK_TEST_VIDEO", {})); dir.isDirectory()) {
            auto ps = mc.library().presets();
            const int q = mc.library().quickIndex();
            ps[(size_t)q].material = 1; ps[(size_t)q].syncCheck = true;
            mc.library().setPresets(ps, q);
            mc.library().add({ dir.getChildFile("t.mov") });
            auto wait = [&] { for (int i = 0; i < 300; ++i) { juce::MessageManager::getInstance()->runDispatchLoopUntil(100); bool busy = false; for (int k = 0; k < mc.library().size(); ++k) busy = busy || mc.library().at(k).state != Item::State::Ready || mc.library().at(k).syncRunning; if (!busy) break; } };
            wait();
            mc.library().setExerciseVideo(juce::File());   // (none: the video file brings its own picture)
            auto dump = [&](const char* what) { for (int k = 0; k < mc.library().size(); ++k) { auto& it = mc.library().at(k); if (it.removed) continue; std::printf("sync test (%s) %s:", what, it.file.getFileName().toRawUTF8()); for (auto& c : it.checks) if (c.id.rfind("sync", 0) == 0 || c.id == "picture") std::printf(" [%s: %s]", c.label.c_str(), c.value.c_str()); std::printf("\n"); } };
            dump("video as the submission");
            mc.library().add({ dir.getChildFile("Huber_Lena_Ex3.wav") });
            wait();
            mc.library().setExerciseVideo(dir.getChildFile("t.mov"));
            wait();
            dump("exercise video, WAV 120 ms late");
        }
        // the Start page with picture and sync, and the criteria window with an assignment read into it
        {
            auto ps = mc.library().presets();
            const int q = mc.library().quickIndex();
            ps[(size_t)q].material = 1; ps[(size_t)q].syncCheck = true;
            ps[(size_t)q].dupPercent = 80.0; ps[(size_t)q].truePeakMax = -1.0; ps[(size_t)q].truePeakWarn = 0.0; ps[(size_t)q].sampleRate = 48000.0;   // (the values the test below changes)
            ps[(size_t)q].assignment = "Abgabe: WAV, 48 kHz, 24 Bit, Stereo\nLautheit -23 LUFS, True Peak max. -1 dBTP\nTechnik und Abgabeformat: 4 Punkte\nSounddesign: 8 Punkte\nMischung: 6 Punkte\nKreativit\xc3\xa4t: 2 Punkte\nGesamt: 20 Punkte";
            mc.library().setPresets(ps, q);
            mc.library().setPreset(mc.library().quickIndex());
            mc.refreshAllForTests();
            mc.showPage(MainComponent::Page::Start);
            shot(mc, out, "33_start_picture_sync");
            if (auto* w = mc.criteriaWindowForTests()) {
                juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
                auto* c = w->getContentComponent();
                const auto img = c->createComponentSnapshot(c->getLocalBounds(), true, 2.0f);
                juce::PNGImageFormat png;
                const juce::File f = out.getChildFile("34_criteria.png");
                f.deleteFile();
                if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
                // the same window scrolled to the sync: what the sync is judged by
                {
                    std::function<juce::Component*(juce::Component*)> find = [&](juce::Component* x) -> juce::Component* {
                        if (auto* b = dynamic_cast<juce::TextButton*>(x); b && b->getButtonText() == T("Movement")) return b;
                        for (auto* k : x->getChildren()) if (auto* hit = find(k)) return hit;
                        return nullptr;
                    };
                    auto* b = find(c);
                    auto* v = b != nullptr ? b->findParentComponentOfClass<juce::Viewport>() : nullptr;   // the page's, not a text field's
                    if (v != nullptr && b != nullptr && v->getViewedComponent() != nullptr) {
                        const int y = v->getViewedComponent()->getLocalPoint(b, juce::Point<int>()).y;
                        v->setViewPosition(0, std::max(0, y - 200));
                        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
                        const auto img2 = c->createComponentSnapshot(c->getLocalBounds(), true, 2.0f);
                        const juce::File f2 = out.getChildFile("34b_criteria_sync.png");
                        f2.deleteFile();
                        if (auto os = f2.createOutputStream()) png.writeImageToStream(img2, *os);
                        v->setViewPosition(0, 0);
                    }
                }
                // changes in the criteria window show on the Start page at once (one preset, both ways):
                // copies 80 -> 100 %, true peak -1 -> -2 dBTP, sample rate 96 kHz, typed into the window as Bernd would
                std::function<void(juce::Component*, std::function<void(juce::Component*)>)> walk = [&](juce::Component* comp, std::function<void(juce::Component*)> fn) {
                    fn(comp); for (auto* k : comp->getChildren()) walk(k, fn); };
                bool copiesDone = false, tpDone = false, rateDone = false;
                walk(c, [&](juce::Component* comp) {
                    if (auto* e = dynamic_cast<juce::TextEditor*>(comp)) {
                        if (!copiesDone && e->getText() == "80") { e->setText("100", true); copiesDone = true; }
                        else if (!tpDone && e->getText() == "-1") { e->setText("-2", true); tpDone = true; }
                    }
                    if (auto* cb = dynamic_cast<juce::ComboBox*>(comp); cb && !rateDone && cb->getNumItems() == 7 && cb->getItemText(4).contains("96")) { cb->setSelectedItemIndex(4, juce::sendNotificationSync); rateDone = true; }
                });
                juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
                const Preset& qp = mc.library().presets()[(size_t)mc.library().quickIndex()];
                std::printf("criteria -> start: copies %.0f %%, true peak %.1f dBTP, sample rate %.0f Hz (typed: %d %d %d)\n", qp.dupPercent, qp.truePeakMax, qp.sampleRate, copiesDone, tpDone, rateDone);
                w->setVisible(false);
                shot(mc, out, "35_start_after_criteria");
            }
        }
    }
    }
    // ---- the grading folder: the list, its settings and reviews in a folder of its own; points changed after grading ----
    {
        const juce::File folio = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("mark_snap_folio").getChildFile("Ex 3 Foley");
        folio.getParentDirectory().deleteRecursively();
        MainComponent mc(false);
        mc.setThemeMode(ThemeMode::Dark);
        mc.setVisible(true);
        mc.setSize(1280, 840);
        mc.showPage(MainComponent::Page::Start);
        shot(mc, out, "40_start_folio_buttons");
        mc.addFiles({ tmp });
        mc.library().waitForAll(60000);
        {   // the quick selection: points, 5 at most
            auto ps = mc.library().presets(); const int q = mc.library().quickIndex();
            ps[(size_t)q].grading.mode = Grading::Mode::Points; ps[(size_t)q].grading.pointsMax = 5; ps[(size_t)q].grading.passPoints = 3; ps[(size_t)q].grading.pointsRounding = 0.5;
            mc.library().setPresets(ps, q);
        }
        for (int i = 0; i < mc.library().size(); ++i) {
            auto& it = mc.library().at(i);
            const auto n = it.file.getFileName();
            if (n.startsWith("Huber")) { it.reviewed = true; it.input.exercisePoints = 4; mc.library().reviewChanged(it); }
            if (n.startsWith("Bauer")) { it.reviewed = true; it.input.exercisePoints = 2; mc.library().reviewChanged(it); }
        }
        mc.library().saveDirtyReviews();
        mc.makeFolioForTests(folio);
        const int reviews = folio.getChildFile("Reviews").getNumberOfChildFiles(juce::File::findFiles, "*.json");
        std::printf("folio: %s, %d reviews in it\n", folio.getFullPathName().toRawUTF8(), reviews);
        if (!folio.getChildFile("MARK grading folder.json").existsAsFile() || reviews < 2) { std::printf("FAIL: the grading folder was not written\n"); return 1; }
        // the maximum 5 -> 10: the question, with the files before and after
        Grading from = mc.library().presets()[(size_t)mc.library().presetIndex()].grading, to = from;
        to.pointsMax = 10;
        {
            auto ps = mc.library().presets(); const int pi = mc.library().presetIndex();
            ps[(size_t)pi].grading = to; mc.library().setPresets(ps, pi);
        }
        mc.askRescaleForTests(from, to);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
        for (int w = 0; w < juce::TopLevelWindow::getNumTopLevelWindows(); ++w)
            if (auto* aw = dynamic_cast<juce::AlertWindow*>(juce::TopLevelWindow::getTopLevelWindow(w))) {
                const auto img = aw->createComponentSnapshot(aw->getLocalBounds(), true, 2.0f);
                juce::PNGImageFormat png;
                const juce::File f = out.getChildFile("41_points_changed.png");
                f.deleteFile();
                if (auto os = f.createOutputStream()) png.writeImageToStream(img, *os);
                std::printf("wrote %s\n", f.getFullPathName().toRawUTF8());
                aw->exitModalState(0);
                aw->setVisible(false);
            }
        juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
        {   // "Scale along"
            auto ps = mc.library().presets(); const int pi = mc.library().presetIndex();
            ps[(size_t)pi].grading = to; mc.library().setPresets(ps, pi);
        }
        mc.library().rescaleHandPoints(from, to);
        double huber = -1;
        for (int i = 0; i < mc.library().size(); ++i) if (mc.library().at(i).file.getFileName().startsWith("Huber")) huber = mc.library().at(i).input.exercisePoints;
        std::printf("rescaled: Huber %.1f of 10\n", huber);
        if (huber != 8.0) { std::printf("FAIL: 4 of 5 did not become 8 of 10\n"); return 1; }
        mc.library().saveDirtyReviews();
        mc.showPage(MainComponent::Page::Start);
        shot(mc, out, "42_start_folio_open");
        // the folder opened again (in a new window): the files, the points and the maximum come back
        MainComponent mc2(false);
        mc2.setThemeMode(ThemeMode::Dark);
        mc2.setVisible(true);
        mc2.setSize(1280, 840);
        mc2.openFolioForTests(folio);
        mc2.library().waitForAll(60000);
        double h2 = -1;
        for (int i = 0; i < mc2.library().size(); ++i) if (mc2.library().at(i).file.getFileName().startsWith("Huber")) h2 = mc2.library().at(i).input.exercisePoints;
        const double max2 = mc2.library().presets()[(size_t)mc2.library().presetIndex()].grading.pointsMax;
        std::printf("folio opened again: %d files, Huber %.1f of %.0f\n", mc2.library().size(), h2, max2);
        if (mc2.library().size() < 3 || h2 != 8.0 || max2 != 10.0) { std::printf("FAIL: the grading folder did not come back as it was\n"); return 1; }
        // a criterion added after grading: open for the files already reviewed, the others keep their points
        {
            auto ps = mc2.library().presets(); const int pi = mc2.library().presetIndex();
            Criterion c; c.id = newCriterionId(); c.name = "Sync Türknall"; c.maxPoints = 10;
            ps[(size_t)pi].grading.criteria.insert(ps[(size_t)pi].grading.criteria.begin() + 1, c);
            mc2.library().setPresets(ps, pi);
        }
        int open = 0;
        for (int i = 0; i < mc2.library().size(); ++i) {
            if (mc2.library().at(i).file.getFileName().startsWith("Huber")) { mc2.library().select(i); open = (int)mc2.library().openCriteria(mc2.library().at(i)).size(); }
        }
        std::printf("criterion added: Huber has %d open\n", open);
        if (open != 1) { std::printf("FAIL: the new criterion is not open for a reviewed file\n"); return 1; }
        mc2.showPage(MainComponent::Page::Review);
        mc2.showSideTab(1);
        mc2.refreshAllForTests();
        shot(mc2, out, "43_folio_review_open_criterion");
        {   // the quick selection back to 5 points (the settings are shared with the other shots)
            auto ps = mc2.library().presets(); const int q = mc2.library().quickIndex();
            ps[(size_t)q].grading = from;
            savePresets(ps);
            mc2.library().setPresets(ps, q);
        }
    }
    return 0;
}
