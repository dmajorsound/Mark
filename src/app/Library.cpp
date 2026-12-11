#include "Library.h"
#include "Lang.h"
#include "Theme.h"
#include "Media.h"
#include "Speech.h"
#include "Picture.h"
#include "SceneAI.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <map>
#include <thread>
#include <set>

namespace mark {

static juce::StringArray videoExtensions() { return { "mp4", "mov", "m4v", "mkv", "mxf", "avi" }; }
static juce::StringArray extensions() { juce::StringArray e { "wav", "wave", "bwf", "aif", "aiff", "flac", "mp3", "m4a", "aac", "ogg" }; e.addArray(videoExtensions()); return e; }
bool Library::isVideo(const juce::File& f) { return videoExtensions().contains(f.getFileExtension().trimCharactersAtStart(".").toLowerCase()); }

bool Library::canOpen(const juce::File& f) {
    return f.existsAsFile() && extensions().contains(f.getFileExtension().trimCharactersAtStart(".").toLowerCase());
}
bool Library::canOpenOrFolder(const juce::File& f) { return f.isDirectory() || canOpen(f) || isMoodleZip(f) || isWorksheet(f) || f.hasFileExtension("rpp"); }

juce::String Library::wildcard() {
    juce::StringArray w; for (auto& e : extensions()) w.add("*." + e);
    w.add("*.zip"); w.add("*.csv"); w.add("*.rpp");
    return w.joinIntoString(";");
}

// The standard place; it also keeps a small note (data_folder.txt) with the folder Bernd chose, if he chose one
juce::File defaultDataFolder() {
    auto f = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    f = f.getChildFile("Application Support");
   #endif
    f = f.getChildFile("dmajorsound").getChildFile("MARK");
    f.createDirectory();
    return f;
}
static juce::File dataFolderNote() { return defaultDataFolder().getChildFile("data_folder.txt"); }

static juce::CriticalSection dataFolderLock;
static juce::File dataFolderCached;   // read once; set again after a move
static void appDataFolderReset() { const juce::ScopedLock sl(dataFolderLock); dataFolderCached = juce::File(); }

juce::File appDataFolder() {
    const juce::ScopedLock sl(dataFolderLock);
    auto& cached = dataFolderCached;
    if (cached == juce::File()) {
        cached = defaultDataFolder();
        const auto chosen = dataFolderNote().loadFileAsString().trim();
        if (chosen.isNotEmpty() && juce::File::isAbsolutePath(chosen)) {
            const juce::File c(chosen);
            if (c.isDirectory() || c.createDirectory()) cached = c;   // not reachable (unplugged drive): the standard place
        }
    }
    return cached;
}

// Moves everything MARK keeps (reviews, presets, sessions, layouts, models) into the new folder and uses it from now
// on. Copies first and only deletes the old files when every copy worked. to == {} : back to the standard place.
bool moveAppDataFolder(juce::File to, juce::String& error) {
    const juce::File from = appDataFolder(), standard = defaultDataFolder();
    if (to == juce::File()) to = standard;
    if (to == from) return true;
    if (to.isAChildOf(from)) { error = T("The new folder cannot be inside the current data folder."); return false; }
    if (!to.createDirectory()) { error = TF("Cannot create {1}", to.getFullPathName()); return false; }
    juce::Array<juce::File> moved;
    for (const auto& f : from.findChildFiles(juce::File::findFilesAndDirectories, false)) {
        if (f == dataFolderNote()) continue;                  // the note stays where MARK looks for it
        if (f.getFileName().startsWithChar('.')) continue;    // .DS_Store and the like
        const juce::File dst = to.getChildFile(f.getFileName());
        if (dst.exists()) { error = TF("{1} already exists in the new folder. Choose an empty folder.", f.getFileName()); return false; }
        const bool ok = f.isDirectory() ? f.copyDirectoryTo(dst) : f.copyFileTo(dst);
        if (!ok) { error = TF("Cannot copy {1}", f.getFileName()); for (auto& m : moved) m.deleteRecursively(); return false; }
        moved.add(dst);
    }
    for (const auto& f : from.findChildFiles(juce::File::findFilesAndDirectories, false))
        if (f != dataFolderNote() && !f.getFileName().startsWithChar('.')) f.deleteRecursively();
    if (to == standard) dataFolderNote().deleteFile();
    else dataFolderNote().replaceWithText(to.getFullPathName());
    if (from != standard && from.findChildFiles(juce::File::findFilesAndDirectories, false).isEmpty()) from.deleteFile();   // the empty old folder
    // from now on: the new place
    appDataFolderReset();
    return true;
}

juce::String Item::displayName() const {
    if (moodle.ok && !lastName.empty())
        return juce::String::fromUTF8(lastName.c_str()) + (firstName.empty() ? juce::String() : ", " + juce::String::fromUTF8(firstName.c_str()));
    if (!parts.isEmpty()) {
        juce::String set;
        Library::channelOfName(file.getFileNameWithoutExtension(), set);
        return set + (parts.size() == 8 ? " (7.1)" : parts.size() == 6 ? " (5.1)" : " (L/R)");
    }
    return file.getFileNameWithoutExtension();
}

int Library::channelOfName(const juce::String& name, juce::String& setName) {
    // the last part after ".", "_", "-" or " " names the channel
    const int cut = juce::jmax(name.lastIndexOfChar('.'), name.lastIndexOfChar('_'), name.lastIndexOfChar('-'), name.lastIndexOfChar(' '));
    if (cut <= 0 || cut >= name.length() - 1) return -1;
    const juce::String tag = name.substring(cut + 1).toLowerCase();
    setName = name.substring(0, cut);
    // slots: L R C LFE, the (side) surrounds Ls/Lss Rs/Rss, the 7.1 rear surrounds Lrs Rrs.
    // A set with rear names but no side surrounds is a 5.1 named the Pro Tools way (Lsr Rsr): see add().
    if (tag == "l") return 0;
    if (tag == "r") return 1;
    if (tag == "c") return 2;
    if (tag == "lfe" || tag == "sw" || tag == "sub") return 3;
    if (tag == "ls" || tag == "sl" || tag == "lss" || tag == "sls") return 4;
    if (tag == "rs" || tag == "sr" || tag == "rss" || tag == "srs") return 5;
    if (tag == "lrs" || tag == "lsr" || tag == "rls" || tag == "lb" || tag == "bl") return 6;
    if (tag == "rrs" || tag == "rsr" || tag == "rb" || tag == "br") return 7;
    return -1;
}

// Dolby E in a channel pair: decoded (FFmpeg), and the chosen programme replaces the carrier. With more channels
// than the pair, the last choice is the file's own PCM channels (the pair left out).
std::function<void(Audio&, juce::String&, const juce::File&)> decodeHookForTests;

static void decodeDolbyEIn(Audio& out, int programme, juce::String& format) {
    const DataStream ds = findSmpte337(out);
    if (ds.pair < 0 || ds.type != 28) return;
    DolbyEStream st; std::string err;
    if (!decodeDolbyE(out, ds.pair, ds.bits, st, err)) { out.dolbyE.error = err; return; }
    const int nprog = (int)st.size.size();
    juce::String pcmName;
    if (out.channels() > 2) {
        juce::StringArray chs;
        for (int c = 0; c < out.channels(); ++c) if (c / 2 != ds.pair) chs.add(juce::String(c + 1));
        pcmName = TF("PCM ch {1}", chs.joinIntoString(" "));
        st.info.programmes.push_back(pcmName.toStdString());
    }
    programme = juce::jlimit(0, (int)st.info.programmes.size() - 1, programme);
    const int bits = out.bitsPerSample;
    if (programme < nprog) {
        Audio p = takeDolbyEProgramme(st, programme);
        p.dolbyE.programmes = st.info.programmes;
        p.bitsPerSample = bits;
        if (p.channels() == 6) p.detectedOrder = 1;   // Dolby E 5.1 is L R C LFE Ls Rs
        out = std::move(p);
    } else {
        out.ch.erase(out.ch.begin() + ds.pair * 2, out.ch.begin() + ds.pair * 2 + 2);
        out.dolbyE = st.info;
        out.dolbyE.programme = programme;
        if (out.channels() == 6) { out.detectedOrder = detectSurroundOrder(out); if (out.detectedOrder == 2) filmToSmpte(out); }
    }
    format << " · Dolby E "_u << juce::String(st.info.config) << " · "_u << TF("programme {1}", juce::String(st.info.programmes[(size_t)programme]));   // i18n: no
}

bool Library::decodeItem(const juce::File& f, const juce::Array<juce::File>& parts, int dolbyProgramme, Audio& out, juce::String& format, juce::String& error) {
    if (parts.isEmpty()) {
        if (!decode(f, out, format, error)) return false;
        decodeDolbyEIn(out, dolbyProgramme, format);
        if (decodeHookForTests) decodeHookForTests(out, format, f);
        if (out.dolbyE.decoded) return true;
        if (out.channels() == 6) {
            out.detectedOrder = detectSurroundOrder(out);
            if (out.detectedOrder == 2) filmToSmpte(out);   // MARK works in ITU/SMPTE order (the check reports the order)
        }
        return true;
    }
    // split mono: every file into its slot; missing ones stay silent and are reported
    static const char* names6[] = { "L", "R", "C", "LFE", "Ls", "Rs" };   // i18n: no
    static const char* names8[] = { "L", "R", "C", "LFE", "Lss", "Rss", "Lrs", "Rrs" };   // i18n: no
    out = Audio();
    out.layout = Audio::Layout::SplitMono;
    std::vector<Audio> mono((size_t)parts.size());
    juce::String fmt0;
    for (int i = 0; i < parts.size(); ++i) {
        if (parts[i] == juce::File()) { if (parts.size() == 8) out.splitMissing.push_back(names8[i]); else if (parts.size() == 6) out.splitMissing.push_back(names6[i]); else out.splitMissing.push_back(i == 0 ? "L" : "R"); continue; }
        juce::String fm, er;
        if (!decode(parts[i], mono[(size_t)i], fm, er)) { error = parts[i].getFileName() + ": " + er; return false; }
        ++out.splitFiles;
        if (fmt0.isEmpty()) { fmt0 = fm; out.tcStartSec = mono[(size_t)i].tcStartSec; out.sampleRate = mono[(size_t)i].sampleRate; out.bitsPerSample = mono[(size_t)i].bitsPerSample; out.lossy = mono[(size_t)i].lossy; }
        if (std::abs(mono[(size_t)i].sampleRate - out.sampleRate) > 0.5) out.splitLengthMismatch = true;
    }
    int64_t len = -1;
    for (auto& m : mono) if (m.channels() > 0) { if (len >= 0 && m.length() != len) out.splitLengthMismatch = true; len = std::max(len, m.length()); }
    if (len <= 0) { error = N("The split files contain no audio."); return false; }
    out.ch.assign((size_t)parts.size(), std::vector<float>((size_t)len, 0.0f));
    for (int i = 0; i < parts.size(); ++i)
        if (mono[(size_t)i].channels() > 0) {
            auto& src = mono[(size_t)i].ch[0];
            std::copy(src.begin(), src.end(), out.ch[(size_t)i].begin());
        }
    const juce::String kind = fmt0.upToFirstOccurrenceOf(" ", false, false);
    const juce::String rest = fmt0.fromFirstOccurrenceOf("· "_u, false, false).replace("PCM ", "");   // i18n: no
    format = kind + " · "_u + TF("split mono, {1} files", out.splitFiles) + " · "_u + rest;
    // Dolby E on two mono files (Mix.L.wav + Mix.R.wav): decoded the same way as from an interleaved pair
    decodeDolbyEIn(out, dolbyProgramme, format);
    if (decodeHookForTests) decodeHookForTests(out, format, f);
    return true;
}

Library::Library() : alive(std::make_shared<std::atomic<bool>>(true)) {
    // the built-in presets, with the quick selection first (setPresets adds it); the quick selection is used
    presetList = Preset::builtIn();
    for (auto& x : presetList) ensureCriterionIds(x.grading);
    setPresets(presetList, -1);
    preset = quickIndex();
}

Library::~Library() {
    *alive = false;
    modelDownload.reset();
    speechPool.removeAllJobs(true, 30000);
    pool.removeAllJobs(true, 20000);
    saveDirtyReviews();
}

// ---------------------------------------------------------------------------------------------------------------------
bool Library::decode(const juce::File& f, Audio& out, juce::String& format, juce::String& error) {
    if (isVideo(f)) {   // a video as the submission: its audio track (the picture plays along, see the analysis job)
        std::string err;
        if (!decodeAudioTrack(f.getFullPathName().toStdString(), out, err)) { error = juce::String(err); return false; }
        format = f.getFileExtension().trimCharactersAtStart(".").toUpperCase() + ", " + juce::String(out.sampleRate / 1000.0, 1) + " kHz"   // i18n: no
                 + (out.bitsPerSample > 0 ? " " + juce::String(out.bitsPerSample) + " bit" : juce::String());   // i18n: no
        return true;
    }
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f));
    if (!rd) { error = N("This file cannot be read (unknown or damaged format)."); return false; }
    const int nc = (int)rd->numChannels;
    const juce::int64 n = rd->lengthInSamples;
    if (nc <= 0 || n <= 0) { error = N("The file contains no audio."); return false; }
    if (n > (juce::int64)rd->sampleRate * 60 * 60 * 4) { error = N("The file is longer than 4 hours."); return false; }
    // BWF: the time reference (samples since midnight) is the timecode of the first sample
    {
        const juce::String tr = rd->metadataValues.getValue("TimeReference", rd->metadataValues.getValue(juce::WavAudioFormat::bwavTimeReference, "0"));
        const juce::int64 samples = tr.getLargeIntValue();
        out.tcStartSec = samples > 0 && rd->sampleRate > 0 ? (double)samples / rd->sampleRate : 0.0;
    }
    const juce::String ext = f.getFileExtension().trimCharactersAtStart(".").toLowerCase();
    out.sampleRate = rd->sampleRate;
    out.lossy = ext == "mp3" || ext == "m4a" || ext == "aac" || ext == "ogg";
    out.bitsPerSample = out.lossy ? 0 : (int)rd->bitsPerSample;
    out.ch.assign((size_t)nc, std::vector<float>((size_t)n));
    std::vector<float*> ptr((size_t)nc);
    for (int c = 0; c < nc; ++c) ptr[(size_t)c] = out.ch[(size_t)c].data();
    // in blocks: large files without a second full copy
    const int block = 1 << 18;
    for (juce::int64 pos = 0; pos < n; pos += block) {
        const int len = (int)std::min<juce::int64>(block, n - pos);
        std::vector<float*> dst((size_t)nc);
        for (int c = 0; c < nc; ++c) dst[(size_t)c] = ptr[(size_t)c] + pos;
        if (!rd->read(dst.data(), nc, pos, len)) { error = N("Reading the file failed."); return false; }
    }
    juce::String kind = ext == "aif" || ext == "aiff" ? "AIFF" : ext.toUpperCase();
    if (ext == "wave" || ext == "bwf") kind = "WAV";
    juce::String fmt = kind;
    if (!out.lossy) fmt << (rd->usesFloatingPointData ? " · float "_u : " · PCM "_u) << juce::String(rd->sampleRate / 1000.0, rd->sampleRate == 44100.0 ? 1 : 0) << " kHz " << (int)rd->bitsPerSample << " bit";   // i18n: no
    else fmt << " · "_u << juce::String(rd->sampleRate / 1000.0, rd->sampleRate == 44100.0 ? 1 : 0) << " kHz";   // i18n: no
    format = fmt;
    return true;
}

static std::shared_ptr<Peaks> makePeaks(const Audio& a) {
    auto p = std::make_shared<Peaks>();
    const int nc = a.channels();
    const juce::int64 n = a.length(), nb = (n + p->bucket - 1) / p->bucket;
    p->mn.assign((size_t)nc, std::vector<float>((size_t)nb, 0.0f));
    p->mx.assign((size_t)nc, std::vector<float>((size_t)nb, 0.0f));
    for (int c = 0; c < nc; ++c) {
        const float* x = a.ch[(size_t)c].data();
        for (juce::int64 b = 0; b < nb; ++b) {
            float lo = 0.0f, hi = 0.0f;
            for (juce::int64 i = b * p->bucket, e = std::min(n, i + p->bucket); i < e; ++i) { lo = std::min(lo, x[i]); hi = std::max(hi, x[i]); }
            p->mn[(size_t)c][(size_t)b] = lo; p->mx[(size_t)c][(size_t)b] = hi;
        }
    }
    return p;
}

std::shared_ptr<Spectro> computeSpectro(const Audio& a, int64_t s0, int64_t s1, int cols, int rows,
                                        const std::atomic<int>* generation, int myGeneration) {
    auto s = std::make_shared<Spectro>();
    const int64_t n = a.length();
    const int nc = a.channels();
    s0 = std::max<int64_t>(0, s0); s1 = std::min(n, s1);
    if (nc == 0 || s1 <= s0 || cols <= 0 || rows <= 0) return s;
    const double fs = a.sampleRate;
    s->cols = cols; s->rows = rows;
    s->startSec = (double)s0 / fs;
    s->secondsPerCol = (double)(s1 - s0) / fs / cols;
    s->v.assign((size_t)cols * (size_t)rows, 0);

    std::vector<int> used;
    for (int c = 0; c < nc; ++c) if (!((nc == 6 || nc == 8) && c == 3)) used.push_back(c);   // the LFE is left out
    const float chNorm = 1.0f / (float)std::max<size_t>(1, used.size());

    struct Res { int order, size; std::unique_ptr<juce::dsp::FFT> fft; std::vector<float> win, buf; };
    Res res[2];
    const int orders[2] = { 13, 11 };   // 8192 (bass), 2048
    for (int k = 0; k < 2; ++k) {
        res[k].order = orders[k]; res[k].size = 1 << orders[k];
        res[k].fft = std::make_unique<juce::dsp::FFT>(orders[k]);
        res[k].win.resize((size_t)res[k].size);
        for (int i = 0; i < res[k].size; ++i)
            res[k].win[(size_t)i] = 0.5f - 0.5f * std::cos(2.0f * juce::MathConstants<float>::pi * (float)i / (float)(res[k].size - 1));
        res[k].buf.resize((size_t)res[k].size * 2);
    }
    // rows: centre frequency and edges (log scale)
    const double fLo = 30.0, fHi = std::min(20000.0, fs * 0.5);
    std::vector<double> fc((size_t)rows), fa((size_t)rows), fb((size_t)rows), wLow((size_t)rows);
    for (int r = 0; r < rows; ++r) {
        fa[(size_t)r] = fLo * std::pow(fHi / fLo, (double)r / rows);
        fb[(size_t)r] = fLo * std::pow(fHi / fLo, (double)(r + 1) / rows);
        fc[(size_t)r] = std::sqrt(fa[(size_t)r] * fb[(size_t)r]);
        // weight of the long FFT: 1 below 350 Hz, 0 above 700 Hz, log-linear between
        const double t = std::log(fc[(size_t)r] / 350.0) / std::log(2.0);
        wLow[(size_t)r] = juce::jlimit(0.0, 1.0, 1.0 - t);
    }
    std::vector<float> dbRow[2];
    dbRow[0].resize((size_t)rows); dbRow[1].resize((size_t)rows);

    for (int col = 0; col < cols; ++col) {
        if (generation && generation->load() != myGeneration) return nullptr;   // a newer view is wanted
        const int64_t centre = s0 + (int64_t)(((double)col + 0.5) * (double)(s1 - s0) / cols);
        for (int k = 0; k < 2; ++k) {
            Res& R = res[k];
            const int N = R.size;
            // only the resolution that is needed for this column
            bool needed = false;
            for (int r = 0; r < rows && !needed; ++r) needed = k == 0 ? wLow[(size_t)r] > 0 : wLow[(size_t)r] < 1;
            if (!needed) continue;
            const int64_t start = centre - N / 2;
            for (int i = 0; i < N; ++i) {
                const int64_t j = start + i;
                float m = 0.0f;
                if (j >= 0 && j < n) for (int c : used) m += a.ch[(size_t)c][(size_t)j];
                R.buf[(size_t)i] = m * chNorm * R.win[(size_t)i];
            }
            std::fill(R.buf.begin() + N, R.buf.end(), 0.0f);
            R.fft->performFrequencyOnlyForwardTransform(R.buf.data(), true);
            const double bw = fs / N;
            const float norm = 4.0f / (float)N;   // a sine of amplitude A reads A (Hann window)
            for (int r = 0; r < rows; ++r) {
                const double ba = fa[(size_t)r] / bw, bb = fb[(size_t)r] / bw;
                float mag;
                if (bb - ba < 1.0) {
                    // narrower than a bin: interpolate between the two nearest bins (no steps in the low end)
                    const double x = juce::jlimit(1.0, (double)(N / 2 - 2), fc[(size_t)r] / bw);
                    const int i0 = (int)std::floor(x);
                    const float t = (float)(x - i0);
                    mag = R.buf[(size_t)i0] * (1.0f - t) + R.buf[(size_t)i0 + 1] * t;
                } else {
                    mag = 0.0f;
                    for (int b = std::max(1, (int)std::ceil(ba)); b <= std::min(N / 2 - 1, (int)std::floor(bb)); ++b) mag = std::max(mag, R.buf[(size_t)b]);
                }
                dbRow[k][(size_t)r] = 20.0f * std::log10(std::max(1e-9f, mag * norm));
            }
        }
        for (int r = 0; r < rows; ++r) {
            const double w = wLow[(size_t)r];
            const float db = (float)(w * (w > 0 ? dbRow[0][(size_t)r] : 0.0f) + (1.0 - w) * (w < 1 ? dbRow[1][(size_t)r] : 0.0f));
            s->v[(size_t)col * (size_t)rows + (size_t)r] = (uint8_t)juce::jlimit(0, 255, (int)std::lround((db + 120.0f) * 255.0f / 120.0f));
        }
    }
    return s;
}

// the overview of the whole file: up to 8000 columns (a column every 5 ms at most), 512 rows
static std::shared_ptr<Spectro> makeSpectro(const Audio& a) {
    const int64_t n = a.length();
    const int cols = (int)std::max<int64_t>(1, std::min<int64_t>(8000, n / std::max<int64_t>(1, (int64_t)(a.sampleRate * 0.005))));
    return computeSpectro(a, 0, n, cols, 512);
}

// ---------------------------------------------------------------------------------------------------------------------
struct Library::Job final : juce::ThreadPoolJob {
    Job(Library& l, Item& i, bool analyse, bool keepAudio)
        : juce::ThreadPoolJob("MARK analysis")   /* i18n: no */, lib(&l), item(&i), alive(l.alive), file(i.file), parts(i.parts), programme(i.dolbyProgramme), doAnalysis(analyse), keep(keepAudio) {}
    JobStatus runJob() override {
        auto audio = std::make_shared<Audio>();
        juce::String format, error;
        const bool ok = decodeItem(file, parts, programme, *audio, format, error);
        Report rep;
        std::shared_ptr<const Peaks> pk;
        std::shared_ptr<const Spectro> sp;
        std::vector<uint32_t> fp;
        if (ok && doAnalysis && !shouldExit()) { rep = analyze(*audio); pk = makePeaks(*audio); sp = makeSpectro(*audio); fp = audioFingerprint(*audio); }
        if (shouldExit()) return jobHasFinished;
        auto flag = alive; Library* l = lib; Item* it = item;
        const bool analysed = doAnalysis, keepAudio = keep;
        std::shared_ptr<const Audio> keptAudio = keepAudio ? std::shared_ptr<const Audio>(audio) : nullptr;
        juce::MessageManager::callAsync([=, rep = std::move(rep), fp = std::move(fp)]() mutable {
            if (!*flag) return;
            if (!ok) { it->state = Item::State::Failed; it->error = error; }
            else {
                // the audio stays only while this file is still the selected one
                if (keepAudio && l->current() == it) it->audio = keptAudio;
                if (analysed) {
                    it->report = std::move(rep); it->peaks = pk; it->spectro = sp; it->format = format; it->state = Item::State::Ready;
                    it->fingerprint = std::move(fp);
                    it->tcStart = it->report.tcStartSec > 0 ? it->report.tcStartSec : l->defaultStart;
                    l->apply(*it);
                    if (!it->reviewLoaded) { it->reviewLoaded = true; l->loadReview(*it); if (!it->ignoredChecks.empty()) l->apply(*it); }   // ignored findings aside
                    l->computeResult(*it);
                    // the others that sound almost the same get the note too
                    for (auto& o : l->items)
                        if (o.get() != it && o->state == Item::State::Ready && !o->fingerprint.empty()) {
                            const juce::String a = it->file.getFullPathName(), b = o->file.getFullPathName();
                            auto f = l->dupCache.find(a < b ? a + "|" + b : b + "|" + a);
                            if (f != l->dupCache.end() && f->second.similarity >= l->dupLimit()) { l->apply(*o); l->computeResult(*o); }
                        }
                    // a video as the submission brings its own picture
                    if (isVideo(it->file) && !l->sharedReel && (!it->reel || it->reel->clips.empty())) {
                        it->reel = std::make_shared<Reel>();
                        addClip(*it->reel, it->file, it->tcStart, it->report.durationSec);
                        for (auto& c : it->reel->clips) { c.at = 0.0; c.byTimecode = false; }
                    }
                    l->startSync(*it);
                    l->startSpeech(*it);
                    l->startSense(*it);
                }
            }
            if (l->onChange) l->onChange();
        });
        return jobHasFinished;
    }
    Library* lib; Item* item;
    std::shared_ptr<std::atomic<bool>> alive;
    juce::File file;
    juce::Array<juce::File> parts;
    int programme = 0;
    bool doAnalysis, keep;
};

juce::Array<juce::File> Library::unpackZip(const juce::File& zip) {
    // into the data folder (Sessions/<zip name>), so the download folder stays as it is
    juce::Array<juce::File> out;
    juce::ZipFile z(zip);
    const juce::File dest = appDataFolder().getChildFile("Sessions").getChildFile(zip.getFileNameWithoutExtension());
    dest.createDirectory();
    const auto r = z.uncompressTo(dest, true);
    if (r.failed()) { lastAddMessage = TF("The ZIP could not be unpacked: {1}", r.getErrorMessage()); return out; }
    out.add(dest);
    return out;
}

double Item::rppStartSeconds() const {
    if (!rpp) return 0.0;
    int r = rppStart;
    if (r == -2) r = rpp->regionForFile(file.getFileName().toStdString());   // a region render: this file's region
    if (r >= 0 && r < (int)rpp->markers.size()) return rpp->markers[(size_t)r].position;
    if (r == -3) return 0.0;
    return rpp->renderStart;
}
juce::String Item::rppStartName() const {
    if (!rpp) return {};
    int r = rppStart;
    if (r == -2) r = rpp->regionForFile(file.getFileName().toStdString());
    if (r >= 0 && r < (int)rpp->markers.size()) return TF("region {1}", juce::String::fromUTF8(rpp->markers[(size_t)r].name.c_str()));
    if (r == -3) return T("project start");
    return T(juce::String(rpp->renderSource));
}

bool Library::attachRpp(Item& it, const juce::File& f, juce::String& error) {
    auto pr = std::make_shared<RppProject>();
    std::string err;
    if (!parseRpp(f.loadFileAsString().toStdString(), *pr, err)) { error = TF("{1} is not a REAPER project", f.getFileName()); return false; }
    if (it.rppFile != f) { it.rppFrames = 0; it.rppStart = -2; }   // another project: its own offset
    it.rppFile = f;
    it.rpp = pr;
    if (it.state == Item::State::Ready) { apply(it); computeResult(it); }   // the project's findings (solo, muted, out of the render)
    if (it.reviewLoaded) reviewChanged(it);   // else: saved with the review once it is loaded (it must not overwrite it)
    return true;
}

void Library::detachRpp(Item& it) {
    it.rppFile = juce::File(); it.rpp.reset(); it.rppFrames = 0; it.rppStart = -2;
    if (it.state == Item::State::Ready) { apply(it); computeResult(it); }
    reviewChanged(it);
}

void Library::add(const juce::Array<juce::File>& dropped) {
    lastAddMessage.clear();
    // a Moodle ZIP is unpacked, a CSV is the grading worksheet, folders bring every audio file in them
    juce::Array<juce::File> files, folders;
    juce::Array<juce::File> rpps, droppedRpps;   // REAPER projects: to the submission they belong to (see the end)
    for (const auto& f : dropped) {
        if (f.hasFileExtension("rpp")) { rpps.add(f); droppedRpps.add(f); continue; }
        if (f.isDirectory()) folders.add(f);
        else if (isMoodleZip(f)) folders.addArray(unpackZip(f));
        else if (isWorksheet(f)) {
            Worksheet w;
            if (w.load(f.loadFileAsString().toStdString())) {
                sheet = std::move(w); sheetFile = f; worksheetLoaded = true;
                lastAddMessage = TF("Grading worksheet: {1} students", (int)sheet.rows.size() - 1);
            } else lastAddMessage = TF("{1} is not a Moodle grading worksheet", f.getFileName());
        }
        else files.add(f);
    }
    for (const auto& d : folders)
        for (const auto& e : juce::RangedDirectoryIterator(d, true, "*", juce::File::findFiles))
            if (!e.isHidden() && canOpen(e.getFile())) files.add(e.getFile());
            else if (!e.isHidden() && e.getFile().hasFileExtension("rpp")) rpps.add(e.getFile());
            else if (!e.isHidden() && isWorksheet(e.getFile()) && !worksheetLoaded) add({ e.getFile() });
    // split mono sets (Pro Tools "Mix.L.wav", "Mix.C.wav" ... or "_L", "_C" ...): one entry per set.
    // The key of a set: its folder and its name without the channel tag.
    auto setKey = [](const juce::File& f, int& slot) {
        juce::String setName;
        slot = channelOfName(f.getFileNameWithoutExtension(), setName);
        return f.getParentDirectory().getFullPathName() + "/" + setName.toLowerCase();
    };
    struct Set { juce::Array<juce::File> slot; int count = 0; bool fresh = false; };
    std::map<juce::String, Set> sets;
    juce::Array<juce::File> singles;
    auto inList = [this](const juce::File& f) {
        for (auto& it : items) { if (it->file == f) return true; for (auto& p : it->parts) if (p == f) return true; }
        return false;
    };
    auto put = [](Set& st, int c, const juce::File& f) {
        if (st.slot.isEmpty()) for (int k = 0; k < 8; ++k) st.slot.add(juce::File());
        if (st.slot[c] == juce::File()) ++st.count;
        st.slot.set(c, f);
    };
    for (const auto& f : files) {
        if (!canOpen(f)) continue;
        int c = -1;
        const juce::String key = setKey(f, c);
        if (c < 0) { singles.add(f); continue; }
        auto& st = sets[key];
        put(st, c, f);
        if (!inList(f)) st.fresh = true;
    }
    // files of a set that came in an earlier drop join it: the old entries (the set so far, or a lone file)
    // leave the list and the set is analysed again as a whole
    {
        std::vector<int> absorbed;
        for (int i = 0; i < size(); ++i) {
            const Item& it = *items[(size_t)i];
            juce::Array<juce::File> fs = it.parts;
            if (fs.isEmpty()) fs.add(it.file);
            bool joins = false;
            for (auto& f : fs) {
                if (f == juce::File()) continue;
                int c = -1;
                const juce::String key = setKey(f, c);
                auto st = sets.find(key);
                if (c < 0 || st == sets.end() || !st->second.fresh) continue;
                if (st->second.slot.isEmpty() || st->second.slot[c] == juce::File()) put(st->second, c, f);
                joins = true;
            }
            if (joins) absorbed.push_back(i);
        }
        if (!absorbed.empty()) {
            saveDirtyReviews();
            const Item* was = current();
            bool curGone = false;
            for (int i : absorbed) if (items[(size_t)i].get() == was) curGone = true;
            for (int k = (int)absorbed.size(); --k >= 0;) {
                const int i = absorbed[(size_t)k];
                items[(size_t)i]->removed = true;   // a job may still run on it: it stays alive in the graveyard
                items[(size_t)i]->audio.reset();
                removedItems.push_back(std::move(items[(size_t)i]));
                items.erase(items.begin() + i);
            }
            sel = -1;   // the selection: the same item if it is still there, else the new set (below)
            if (!curGone) for (int i = 0; i < size(); ++i) if (items[(size_t)i].get() == was) sel = i;
        }
    }
    std::vector<std::pair<juce::File, juce::Array<juce::File>>> entries;
    for (auto& f : singles) entries.push_back({ f, {} });
    for (auto& [key, st] : sets) {
        juce::ignoreUnused(key);
        auto has = [&](int c) { return st.slot[c] != juce::File(); };
        // rear names without side surrounds: a 5.1 named Lsr / Rsr
        if (!has(4) && !has(5) && (has(6) || has(7))) { st.slot.set(4, st.slot[6]); st.slot.set(5, st.slot[7]); st.slot.set(6, juce::File()); st.slot.set(7, juce::File()); }
        const bool rear = has(6) || has(7), surround = rear || has(2) || has(3) || has(4) || has(5);
        juce::Array<juce::File> parts;
        if (rear && st.count >= 2) for (int k = 0; k < 8; ++k) parts.add(st.slot[k]);          // 7.1 (missing channels are reported)
        else if (surround && st.count >= 2) for (int k = 0; k < 6; ++k) parts.add(st.slot[k]); // 5.1
        else if (!surround) { parts.add(st.slot[0]); parts.add(st.slot[1]); }                   // split stereo (a lone L or R: the other is reported missing)
        if (parts.isEmpty()) { for (auto& f : st.slot) if (f != juce::File()) entries.push_back({ f, {} }); continue; }
        juce::File first; for (auto& f : parts) if (f != juce::File()) { first = f; break; }
        entries.push_back({ first, parts });
    }
    for (const auto& [f, parts] : entries) {
        bool there = false;
        for (auto& it : items) {
            if (it->file == f) there = true;
            for (auto& p : it->parts) if (p != juce::File() && (p == f || parts.contains(p))) there = true;
        }
        if (there) continue;
        auto it = std::make_unique<Item>();
        it->file = f;
        it->parts = parts;
        it->state = Item::State::Analysing;
        // the student from Moodle's folder or file name
        std::vector<std::string> pathParts;
        for (juce::File p = f; p.getParentDirectory() != p; p = p.getParentDirectory()) pathParts.insert(pathParts.begin(), p.getFileName().toStdString());
        // renamed by MARK earlier? The folder's rename log knows the name Moodle gave it (the student is in there)
        const juce::String was = originalName(f);
        if (was.isNotEmpty()) pathParts.back() = was.toStdString();
        it->moodle = parseMoodlePath(pathParts);
        if (it->moodle.ok) splitName(it->moodle.fullName, it->firstName, it->lastName);
        Item& ref = *it;
        it->order = nextOrder++;
        items.push_back(std::move(it));
        if (sel < 0) sel = (int)items.size() - 1;
        pool.addJob(new Job(*this, ref, true, sel == (int)items.size() - 1), true);
    }
    decideNameOrder();
    // by last name, then first name, then file name (without Moodle: by file name)
    Item* cur = current();
    std::stable_sort(items.begin(), items.end(), [](const std::unique_ptr<Item>& a, const std::unique_ptr<Item>& b) {
        const int c = a->displayName().compareNatural(b->displayName());
        return c != 0 ? c < 0 : a->file.getFileName().compareNatural(b->file.getFileName()) < 0; });
    for (int i = 0; i < size(); ++i) if (items[(size_t)i].get() == cur) sel = i;
    sortItems();
    // REAPER projects: to every file with the same name or in the same folder (a Moodle submission's folder, or files
    // rendered per region next to the project); dropped on its own and nothing matches: to the selected file.
    // In a folder with several projects each file keeps the newest.
    for (const auto& r : rpps) {
        std::vector<Item*> to;
        const juce::String base = r.getFileNameWithoutExtension().toLowerCase();
        for (auto& it : items) {
            const bool sameName = it->file.getFileNameWithoutExtension().toLowerCase() == base;
            const bool sameFolder = it->file.getParentDirectory() == r.getParentDirectory();
            if (!sameName && !sameFolder) continue;
            const bool newer = sameName || it->rppFile == juce::File() || it->rppFile.getParentDirectory() != r.getParentDirectory()
                             || r.getLastModificationTime() >= it->rppFile.getLastModificationTime();
            if (newer) to.push_back(it.get());
        }
        if (to.empty() && droppedRpps.contains(r) && current()) to.push_back(current());
        for (auto* it : to) {
            juce::String err;
            if (!attachRpp(*it, r, err)) { lastAddMessage = err; break; }
        }
        if (!to.empty() && lastAddMessage.isEmpty())
            lastAddMessage = to.size() == 1 ? TF("REAPER project {1} added to {2}", r.getFileName(), to[0]->displayName())
                                            : TF("REAPER project {1} added to {2} files", r.getFileName(), (int)to.size());
    }
    if (onChange) onChange();
}

void Library::select(int i) {
    if (i < 0 || i >= size() || i == sel) return;
    if (auto* old = current()) old->audio.reset();
    sel = i;
    Item& it = *items[(size_t)i];
    if (it.state == Item::State::Ready && !it.audio) pool.addJob(new Job(*this, it, false, true), true);
    // (still analysing: that job keeps no audio, so the audio is loaded once it is ready, see apply)
    if (onChange) onChange();
}

// ---------------------------------------------------------------------------------------------------------------------
// M&E voice search

juce::File Library::modelFile(const char* fileName) {
    // shipped with the app first (Silero VAD), then the downloaded ones
    const auto inApp = juce::File::getSpecialLocation(juce::File::currentApplicationFile).getChildFile("Contents/Resources/Models").getChildFile(fileName);
    if (inApp.existsAsFile()) return inApp;
    return appDataFolder().getChildFile("Models").getChildFile(fileName);
}

bool Library::speechModelsReady() {
    for (const auto& m : speechModels()) if (!modelFile(m.file).existsAsFile()) return false;
    return speechAvailable();
}

double Library::missingModelMegabytes() {
    double mb = 0;
    for (const auto& m : speechModels()) if (!modelFile(m.file).existsAsFile()) mb += m.megabytes;
    return mb;
}

// the sense check needs Silero VAD and Whisper (as the M&E check) and the language model, but not Demucs
static std::vector<SpeechModelInfo> senseModels() {
    std::vector<SpeechModelInfo> v;
    for (const auto& m : speechModels()) if (std::string(m.key) != "demucs") v.push_back(m);
    v.push_back(senseLanguageModel());
    return v;
}

bool Library::senseModelsReady() {
    for (const auto& m : senseModels()) if (!modelFile(m.file).existsAsFile()) return false;
    return speechAvailable();
}

juce::File Library::senseHelper() {
    return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("mark-sense");
}

std::vector<SpeechModelInfo> Library::missingModels() const {
    std::vector<SpeechModelInfo> v;
    if (preset < 0 || preset >= (int)presetList.size()) return v;
    auto want = [&](const SpeechModelInfo& m) {
        if (modelFile(m.file).existsAsFile()) return;
        for (const auto& x : v) if (std::string(x.key) == m.key) return;
        v.push_back(m);
    };
    if (presetList[(size_t)preset].meCheck) for (const auto& m : speechModels()) want(m);
    if (presetList[(size_t)preset].senseCheck) for (const auto& m : senseModels()) want(m);
    return v;
}

double Library::missingMegabytes() const {
    double mb = 0;
    for (const auto& m : missingModels()) mb += m.megabytes;
    return mb;
}

// downloads the missing models one after the other (into a .part file, renamed when complete)
struct Library::ModelDownload : juce::Thread {
    Library& lib; std::shared_ptr<std::atomic<bool>> alive;
    std::vector<SpeechModelInfo> wanted;   // the models the preset needs, fixed when the download starts
    explicit ModelDownload(Library& l) : juce::Thread("MARK model download")   /* i18n: no */, lib(l), alive(l.alive), wanted(l.missingModels()) {}
    ~ModelDownload() override { stopThread(10000); }
    void post(double p, juce::String text, bool finished, bool ok) {
        auto flag = alive; Library* l = &lib;
        juce::MessageManager::callAsync([=] {
            if (!*flag) return;
            l->modelDownloadProgress = p; l->modelDownloadText = text; l->modelDownloadFailed = finished && !ok;
            if (finished) { l->downloading = false; if (ok) l->startSpeechSearch(); }
            if (l->onChange) l->onChange();
        });
    }
    void run() override {
        const auto dir = appDataFolder().getChildFile("Models");
        dir.createDirectory();
        double total = 0, done = 0;
        for (const auto& m : wanted) total += m.megabytes;
        for (const auto& m : wanted) {
            if (modelFile(m.file).existsAsFile()) continue;
            const auto part = dir.getChildFile(juce::String(m.file) + ".part");
            part.deleteFile();
            int status = 0;
            auto in = juce::URL(m.url).createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                                                              .withConnectionTimeoutMs(20000).withNumRedirectsToFollow(8).withStatusCode(&status));
            if (!in || (status != 0 && status >= 400)) { post(0, TF("{1}: download failed (no connection?)", juce::String(m.label)), true, false); return; }
            const int64_t size = in->getTotalLength();
            {
                juce::FileOutputStream out(part);
                if (!out.openedOk()) { post(0, T("Cannot write into the Models folder"), true, false); return; }
                juce::HeapBlock<char> buf(1 << 16);
                int64_t got = 0; uint32_t lastPost = 0;
                while (!threadShouldExit()) {
                    const int n = in->read(buf, 1 << 16);
                    if (n <= 0) break;
                    out.write(buf, (size_t)n);
                    got += n;
                    if (juce::Time::getMillisecondCounter() - lastPost > 250) {
                        lastPost = juce::Time::getMillisecondCounter();
                        const double mb = (double)got / 1048576.0;
                        const double p = total > 0 ? (done + mb) / total : 0;
                        post(p, TF("{1}: {2} of {3} MB", juce::String(m.label), juce::String(mb, 0), juce::String(m.megabytes, 0)), false, false);
                    }
                }
                out.flush();
                if (threadShouldExit()) { part.deleteFile(); return; }
                if (size > 0 && got != size) { part.deleteFile(); post(0, TF("{1}: download incomplete", juce::String(m.label)), true, false); return; }
            }
            part.moveFileTo(dir.getChildFile(m.file));
            done += m.megabytes;
        }
        post(1.0, T("Speech models ready"), true, true);
    }
};

void Library::downloadSpeechModels() {
    if (downloading || missingModels().empty()) return;
    downloading = true;
    modelDownloadText = T("Starting the download ...");
    modelDownload = std::make_unique<ModelDownload>(*this);
    modelDownload->startThread();
    if (onChange) onChange();
}

// decodes the file again (the audio is not kept for every file) and runs Silero VAD -> Demucs -> Whisper
struct Library::SpeechJob final : juce::ThreadPoolJob {
    SpeechJob(Library& l, Item& i) : juce::ThreadPoolJob("MARK voice search")   /* i18n: no */, lib(&l), item(&i), alive(l.alive),
                                     file(i.file), parts(i.parts), programme(i.dolbyProgramme) {}
    JobStatus runJob() override {
        Audio audio; juce::String format, error;
        auto flag = alive; Library* l = lib; Item* it = item;
        MeResult res;
        if (!decodeItem(file, parts, programme, audio, format, error)) res.error = N("The file could not be read again for the voice search.");
        else {
            SpeechModelPaths m;
            for (const auto& info : speechModels()) {
                const std::string path = modelFile(info.file).getFullPathName().toStdString();
                if (std::string(info.key) == "vad") m.vad = path; else if (std::string(info.key) == "demucs") m.demucs = path; else m.whisper = path;
            }
            std::atomic<bool> stop { false };
            uint32_t last = 0;
            // shouldExit() (MARK quits) also stops the search
            std::thread watch([&] { while (!stop) { if (shouldExit() || !*flag) { stop = true; break; } std::this_thread::sleep_for(std::chrono::milliseconds(100)); } });
            res = runMeCheck(audio, m, [&](double p, const std::string& what) {
                if (juce::Time::getMillisecondCounter() - last < 250 && p < 1.0) return;
                last = juce::Time::getMillisecondCounter();
                const juce::String stage(what);
                juce::MessageManager::callAsync([=] {
                    if (!*flag) return;
                    it->meProgress = p; it->meStage = stage;
                    for (auto& c : it->checks)   // live in the Findings row
                        if (c.id == "me") { c.value = juce::String("searching " + juce::String((int)(p * 100)) + " %").toStdString(); c.hint = stage.toStdString(); }
                    if (l->onChange) l->onChange();
                });
            }, &stop);
            const bool quit = stop.load();
            stop = true;
            watch.join();
            if (quit) return jobHasFinished;
        }
        const int prog = programme;
        juce::MessageManager::callAsync([=, res = std::move(res)]() mutable {
            if (!*flag) return;
            it->meRunning = false;
            // another Dolby E programme was chosen meanwhile: this result belongs to the old one, search again
            if (it->dolbyProgramme != prog) { l->startSpeech(*it); return; }
            it->report.me = std::move(res);
            l->apply(*it);
            l->computeResult(*it);
            if (it->report.me.done) l->reviewChanged(*it);   // keep the result
            if (l->onChange) l->onChange();
        });
        return jobHasFinished;
    }
    Library* lib; Item* item;
    std::shared_ptr<std::atomic<bool>> alive;
    juce::File file;
    juce::Array<juce::File> parts;
    int programme = 0;
};

void Library::startSpeech(Item& it) {
    if (it.removed) return;
    if (preset < 0 || !presetList[(size_t)preset].meCheck) return;
    if (it.state != Item::State::Ready || it.report.me.done || it.meRunning) return;
    if (!speechAvailable()) { it.report.me.error = N("This build of MARK has no voice search."); apply(it); return; }
    if (!speechModelsReady()) {
        it.report.me.error = "speech models needed";   // i18n: no (the check says it in MARK's language)
        it.report.me.needModels = true;
        it.report.me.modelMegabytes = missingModelMegabytes();
        apply(it);
        return;
    }
    it.report.me.error.clear();
    it.report.me.needModels = false;
    it.meRunning = true; it.meProgress = 0; it.meStage = "waiting";
    apply(it);
    for (auto& c : it.checks) if (c.id == "me") c.value = "waiting for the voice search";
    speechPool.addJob(new SpeechJob(*this, it), true);
}

void Library::startSpeechSearch() {
    // the selected file first
    if (auto* c = current()) { startSpeech(*c); startSense(*c); }
    for (auto& it : items) { startSpeech(*it); startSense(*it); }
}

// ---------------------------------------------------------------------------------------------------------------------
// speech sense and grammar: decode again, Whisper writes the sentences down, the helper program judges them

struct Library::SenseJob final : juce::ThreadPoolJob {
    SenseJob(Library& l, Item& i) : juce::ThreadPoolJob("MARK speech check")   /* i18n: no */, lib(&l), item(&i), alive(l.alive),
                                    file(i.file), parts(i.parts), programme(i.dolbyProgramme) {}
    JobStatus runJob() override {
        auto flag = alive; Library* l = lib; Item* it = item;
        uint32_t last = 0;
        auto progress = [&](double p, const juce::String& stage) {
            if (juce::Time::getMillisecondCounter() - last < 250 && p < 1.0) return;
            last = juce::Time::getMillisecondCounter();
            juce::MessageManager::callAsync([=] {
                if (!*flag) return;
                it->senseProgress = p; it->senseStage = stage;
                for (auto& c : it->checks)   // live in the Findings row
                    if (c.id == "sense") { c.value = juce::String("checking " + juce::String((int)(p * 100)) + " %").toStdString(); c.hint = stage.toStdString(); }   // i18n: no
                if (l->onChange) l->onChange();
            });
        };
        SenseResult res;
        Audio audio; juce::String format, error;
        std::atomic<bool> stop { false };
        std::thread watch([&] { while (!stop) { if (shouldExit() || !*flag) { stop = true; break; } std::this_thread::sleep_for(std::chrono::milliseconds(100)); } });
        if (!decodeItem(file, parts, programme, audio, format, error)) res.error = N("The file could not be read again for the speech check.");
        else {
            std::string vad, whisper;
            for (const auto& info : speechModels()) {
                if (std::string(info.key) == "vad") vad = modelFile(info.file).getFullPathName().toStdString();
                if (std::string(info.key) == "whisper") whisper = modelFile(info.file).getFullPathName().toStdString();
            }
            // part 1: the sentences (about the first 60 %)
            res = transcribeSentences(audio, vad, whisper, [&](double p, const std::string& what) { progress(0.6 * p, juce::String(what)); }, &stop);
            audio = Audio();   // free the memory before the language model loads
            // part 2: the language model judges every sentence (a separate program: llama.cpp brings its own ggml)
            if (res.error.empty() && !res.sentences.empty() && !stop) judge(res, stop, progress);
            if (res.error.empty() && !stop) res.done = true;
        }
        const bool quit = stop.load();
        stop = true;
        watch.join();
        if (quit) return jobHasFinished;
        const int prog = programme;
        juce::MessageManager::callAsync([=, res = std::move(res)]() mutable {
            if (!*flag) return;
            it->senseRunning = false;
            if (it->dolbyProgramme != prog) { l->startSense(*it); return; }
            it->report.sense = std::move(res);
            l->apply(*it);
            l->computeResult(*it);
            if (it->report.sense.done) l->reviewChanged(*it);   // keep the result
            if (l->onChange) l->onChange();
        });
        return jobHasFinished;
    }
    void judge(SenseResult& res, std::atomic<bool>& stop, const std::function<void(double, const juce::String&)>& progress) {
        const juce::File helper = senseHelper();
        if (!helper.existsAsFile()) { res.error = N("This build of MARK has no language model helper (mark-sense)."); return; }
        const juce::File tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("MARK_sense_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()));
        tmp.createDirectory();
        const juce::File in = tmp.getChildFile("sentences.txt"), out = tmp.getChildFile("answers.txt");
        juce::String lines;
        for (const auto& x : res.sentences) lines << juce::String(x.language) << "\t" << juce::String::fromUTF8(x.text.c_str()).replaceCharacters("\t\r\n", "   ") << "\n";
        in.replaceWithText(lines, false, false, "\n");
        juce::ChildProcess proc;
        juce::StringArray args { helper.getFullPathName(), "--model", modelFile(senseLanguageModel().file).getFullPathName(),   // i18n: no
                                 "--in", in.getFullPathName(), "--out", out.getFullPathName() };   // i18n: no
        if (!proc.start(args, juce::ChildProcess::wantStdOut)) { res.error = N("The language model helper could not be started."); tmp.deleteRecursively(); return; }
        progress(0.6, N("Loading the language model"));
        juce::String pending;
        char buf[256];
        while (proc.isRunning()) {
            if (stop) { proc.kill(); break; }
            const int n = proc.readProcessOutput(buf, sizeof buf);
            if (n <= 0) { juce::Thread::sleep(50); continue; }
            pending += juce::String::fromUTF8(buf, n);
            // "progress <done> <total>" after each sentence
            while (pending.containsChar('\n')) {
                const juce::String line = pending.upToFirstOccurrenceOf("\n", false, false);
                pending = pending.fromFirstOccurrenceOf("\n", false, false);
                juce::StringArray t; t.addTokens(line, " ", "");
                if (t.size() == 3 && t[0] == "progress" && t[2].getIntValue() > 0)   // i18n: no
                    progress(0.6 + 0.4 * t[1].getDoubleValue() / t[2].getDoubleValue(), "Judging sentence " + t[1] + " of " + t[2]);   // i18n: no
            }
        }
        if (stop) { tmp.deleteRecursively(); return; }
        juce::StringArray answers;
        answers.addLines(out.loadFileAsString());
        if (proc.getExitCode() != 0 || answers.size() < (int)res.sentences.size()) {
            res.error = N("The language model could not judge every sentence (is the model complete?).");
        }
        for (int i = 0; i < (int)res.sentences.size() && i < answers.size(); ++i) {
            std::string why;
            res.sentences[(size_t)i].verdict = parseSenseVerdict(answers[i].toStdString(), why);
            res.sentences[(size_t)i].reason = why;
        }
        tmp.deleteRecursively();   // nothing stays behind
    }
    Library* lib; Item* item;
    std::shared_ptr<std::atomic<bool>> alive;
    juce::File file;
    juce::Array<juce::File> parts;
    int programme = 0;
};

void Library::startSense(Item& it) {
    if (it.removed) return;
    if (preset < 0 || !presetList[(size_t)preset].senseCheck) return;
    if (it.state != Item::State::Ready || it.report.sense.done || it.senseRunning) return;
    if (!speechAvailable()) { it.report.sense.error = N("This build of MARK has no speech recognition."); apply(it); return; }
    if (!senseModelsReady()) {
        it.report.sense.error = "language model needed";   // i18n: no (the check says it in MARK's language)
        it.report.sense.needModels = true;
        double mb = 0;
        for (const auto& m : missingModels()) mb += m.megabytes;
        it.report.sense.modelMegabytes = mb;
        apply(it);
        return;
    }
    it.report.sense.error.clear();
    it.report.sense.needModels = false;
    it.senseRunning = true; it.senseProgress = 0; it.senseStage = "waiting";
    apply(it);
    for (auto& c : it.checks) if (c.id == "sense") c.value = "waiting for the speech check";   // i18n: no
    speechPool.addJob(new SenseJob(*this, it), true);   // one after the other with the voice search (both use every core)
}

// ---------------------------------------------------------------------------------------------------------------------
// batch renaming (before the analysis). The files themselves are renamed; every folder keeps a small log
// (.MARK_renamed.json: original name -> current name), so the student from Moodle's original name stays known
// and the last batch can be undone.

static juce::File renameLogOf(const juce::File& folder) { return folder.getChildFile(".MARK_renamed.json"); }

juce::String Library::originalName(const juce::File& f) {
    const auto log = juce::JSON::parse(renameLogOf(f.getParentDirectory()));
    if (auto* a = log["files"].getArray())
        for (auto& e : *a) if (e["now"].toString() == f.getFileName()) return e["original"].toString();
    return {};
}

static void logRename(const juce::File& from, const juce::File& to) {
    const auto logFile = renameLogOf(to.getParentDirectory());
    auto log = juce::JSON::parse(logFile);
    if (!log.isObject()) log = juce::var(new juce::DynamicObject());
    juce::Array<juce::var> files;
    if (auto* a = log["files"].getArray()) files = *a;
    // a file renamed again keeps its very first name
    juce::String original = from.getFileName();
    for (int i = files.size(); --i >= 0;)
        if (files[i]["now"].toString() == from.getFileName()) { original = files[i]["original"].toString(); files.remove(i); }
    if (original != to.getFileName()) {
        auto* e = new juce::DynamicObject();
        e->setProperty("original", original);
        e->setProperty("now", to.getFileName());
        files.add(juce::var(e));
    }
    log.getDynamicObject()->setProperty("files", files);
    logFile.replaceWithText(juce::JSON::toString(log));
}

std::vector<RenameInput> Library::renameInputs(const std::vector<int>& idx) const {
    std::vector<RenameInput> out;
    for (int i : idx) {
        const Item& it = *items[(size_t)i];
        RenameInput in;
        juce::String setName;
        if (!it.parts.isEmpty() && channelOfName(it.file.getFileNameWithoutExtension(), setName) >= 0) in.name = setName.toStdString();
        else { in.name = it.file.getFileNameWithoutExtension().toStdString(); in.ext = it.file.getFileExtension().toStdString(); }
        in.last = it.lastName; in.first = it.firstName; in.id = it.moodle.id;
        in.date = it.file.getLastModificationTime().formatted("%Y-%m-%d").toStdString();
        in.folder = it.file.getParentDirectory().getFileName().toStdString();
        out.push_back(in);
    }
    return out;
}

// the plan for these files, unique in each folder (other files there keep their names and count as taken)
std::vector<RenamePlan> Library::planRename(const std::vector<int>& idxIn, const std::vector<RenameRule>& rules) const {
    std::vector<int> idx;   // (indices that are no longer in the list are left out)
    for (int i : idxIn) if (i >= 0 && i < size()) idx.push_back(i);
    std::vector<RenamePlan> out(idx.size());
    std::map<juce::String, std::vector<size_t>> byFolder;
    for (size_t k = 0; k < idx.size(); ++k) byFolder[items[(size_t)idx[k]]->file.getParentDirectory().getFullPathName()].push_back(k);
    const auto ins = renameInputs(idx);
    for (auto& [folder, ks] : byFolder) {
        std::vector<RenameInput> in;
        std::vector<int> order;   // numbering runs over the whole list, not per folder
        std::set<juce::String> mine;
        for (size_t k : ks) {
            in.push_back(ins[k]);
            order.push_back((int)k);
            const Item& it = *items[(size_t)idx[k]];
            mine.insert(it.file.getFileName().toLowerCase());
            for (auto& p : it.parts) if (p != juce::File()) mine.insert(p.getFileName().toLowerCase());
        }
        std::vector<std::string> taken;
        for (auto& f : juce::File(folder).findChildFiles(juce::File::findFiles, false))
            if (!mine.count(f.getFileName().toLowerCase())) taken.push_back(f.getFileName().toLowerCase().toStdString());
        const auto plans = planRenames(rules, in, taken, order);
        for (size_t j = 0; j < ks.size(); ++j) {
            out[ks[j]] = plans[j];
            const Item& it = *items[(size_t)idx[ks[j]]];
            for (auto& p : it.parts) if (p != juce::File()) ++out[ks[j]].parts;
        }
    }
    return out;
}

// moves files in two steps (to a temporary name, then to the new one), so that A->B and B->C in one batch work;
// on any error everything done so far goes back
static bool moveAll(const std::vector<std::pair<juce::File, juce::File>>& moves, juce::StringArray& errors) {
    std::vector<std::pair<juce::File, juce::File>> done;
    std::vector<juce::File> tmp;
    for (auto& [from, to] : moves) {
        const auto t = from.getSiblingFile(from.getFileName() + ".markrename");
        if (!from.moveFileTo(t)) { errors.add(TF("Cannot rename {1} (open elsewhere, or no permission)", from.getFileName())); break; }
        tmp.push_back(t); done.push_back({ from, to });
    }
    if (done.size() == moves.size()) {
        for (size_t i = 0; i < moves.size(); ++i)
            if (!tmp[i].moveFileTo(moves[i].second)) { errors.add(TF("Cannot name {1}", moves[i].second.getFileName())); break; }
            else tmp[i] = moves[i].second;
    }
    if (errors.isEmpty()) return true;
    for (size_t i = 0; i < tmp.size(); ++i) tmp[i].moveFileTo(done[i].first);   // back to the old names
    return false;
}

int Library::renameItems(const std::vector<int>& idxIn, const std::vector<RenameRule>& rules, juce::StringArray& errors) {
    std::vector<int> idx;
    for (int i : idxIn) if (i >= 0 && i < size()) idx.push_back(i);
    const auto plans = planRename(idx, rules);
    std::vector<std::pair<juce::File, juce::File>> moves;
    struct Change { Item* it; juce::File file; juce::Array<juce::File> parts; juce::File oldReview; };
    std::vector<Change> changes;
    for (size_t k = 0; k < idx.size(); ++k) {
        if (!plans[k].changed) continue;
        Item& it = *items[(size_t)idx[k]];
        Change c { &it, it.file, it.parts, reviewFileFor(it) };
        const juce::String to = juce::String::fromUTF8(plans[k].to.c_str());
        if (it.parts.isEmpty()) {
            c.file = it.file.getSiblingFile(to);
            moves.push_back({ it.file, c.file });
        } else {   // split mono: every part keeps its channel ending (".L.wav" ...)
            juce::String setName;
            channelOfName(it.file.getFileNameWithoutExtension(), setName);
            for (int p = 0; p < it.parts.size(); ++p) {
                const juce::File part = it.parts[p];
                if (part == juce::File()) continue;
                const juce::File np = part.getSiblingFile(to + part.getFileName().substring(setName.length()));
                moves.push_back({ part, np });
                c.parts.set(p, np);
                if (part == it.file) c.file = np;
            }
        }
        changes.push_back(c);
    }
    if (moves.empty() || !moveAll(moves, errors)) return 0;
    for (auto& [from, to] : moves) logRename(from, to);
    lastRename = moves;
    for (auto& c : changes) {
        c.it->file = c.file; c.it->parts = c.parts;
        const auto nr = reviewFileFor(*c.it);   // the saved review follows the file
        if (c.oldReview.existsAsFile() && c.oldReview != nr) c.oldReview.moveFileTo(nr);
        // still being read under the old name: read it again under the new one
        if (c.it->state != Item::State::Ready) { c.it->state = Item::State::Analysing; pool.addJob(new Job(*this, *c.it, true, c.it == current()), true); }
    }
    if (onChange) onChange();
    return (int)moves.size();
}

int Library::undoRename(juce::StringArray& errors) {
    if (lastRename.empty()) return 0;
    std::vector<std::pair<juce::File, juce::File>> back;
    for (auto& [from, to] : lastRename) back.push_back({ to, from });
    std::vector<std::pair<Item*, juce::File>> oldReviews;
    for (auto& it : items) oldReviews.push_back({ it.get(), reviewFileFor(*it) });
    if (!moveAll(back, errors)) return 0;
    for (auto& [from, to] : back) logRename(from, to);
    for (auto& it : items) {
        for (auto& [now, was] : back) {
            if (it->file == now) it->file = was;
            for (int p = 0; p < it->parts.size(); ++p) if (it->parts[p] == now) it->parts.set(p, was);
        }
    }
    for (auto& [it, rf] : oldReviews) { const auto nr = reviewFileFor(*it); if (rf.existsAsFile() && rf != nr) rf.moveFileTo(nr); }
    const int n = (int)back.size();
    lastRename.clear();
    if (onChange) onChange();
    return n;
}

void Library::remove(std::vector<int> idx) {
    std::sort(idx.begin(), idx.end());
    idx.erase(std::unique(idx.begin(), idx.end()), idx.end());
    Item* cur = current();
    saveDirtyReviews();
    for (int k = (int)idx.size(); --k >= 0;) {
        const int i = idx[(size_t)k];
        if (i < 0 || i >= size()) continue;
        items[(size_t)i]->removed = true;
        items[(size_t)i]->audio.reset();
        removedItems.push_back(std::move(items[(size_t)i]));
        items.erase(items.begin() + i);
    }
    // the selection: the same file if it is still there, else the one now in the place of the first removed
    sel = -1;
    for (int i = 0; i < size(); ++i) if (items[(size_t)i].get() == cur) sel = i;
    if (sel < 0 && size() > 0) select(juce::jlimit(0, size() - 1, idx.empty() ? 0 : idx.front()));
    if (onChange) onChange();
}

void Library::setDolbyProgramme(int i, int programme) {
    if (i < 0 || i >= size()) return;
    Item& it = *items[(size_t)i];
    if (it.dolbyProgramme == programme || it.state == Item::State::Analysing || it.state == Item::State::Queued) return;
    it.dolbyProgramme = programme;
    it.state = Item::State::Analysing;
    it.audio.reset();
    reviewChanged(it);
    pool.addJob(new Job(*this, it, true, &it == current()), true);
    if (onChange) onChange();
}

// the REAPER project against the rendered file: findings (solo: a warning; the rest notes) and markers where it happens
static void rppFindings(const Item& it, std::vector<Check>& checks, std::vector<Marker>& markers, int& nextId) {
    if (!it.rpp || it.report.durationSec <= 0) return;
    const double start = it.rppStartSeconds() + it.rppFrames / 25.0;   // (the frame correction at 25 fps: close enough here)
    const auto notes = rppRenderNotes(*it.rpp, start, it.report.durationSec);
    struct Kind { const char* kind; const char* id; const char* label; const char* hint; Status st; };
    static const Kind kinds[] = {
        { "solo",   "rpp_solo",   N("REAPER: tracks on solo"),        N("Only the soloed tracks are in the render. Is that on purpose?"), Status::Warn },
        { "muted",  "rpp_muted",  N("REAPER: muted items"),           N("Muted tracks and items are not in the render."), Status::Info },
        { "after",  "rpp_after",  N("REAPER: items after the end"),   N("These items start after the end of the file: is the render range too short?"), Status::Info },
        { "before", "rpp_before", N("REAPER: items before the start"), N("These items end before the file begins: is the render range right?"), Status::Info } };
    for (const auto& k : kinds) {
        juce::StringArray names;
        int n = 0, marked = 0;
        for (const auto& x : notes) {
            if (x.kind != k.kind) continue;
            ++n;
            const juce::String tr = juce::String::fromUTF8(x.track.c_str()), itn = juce::String::fromUTF8(x.item.c_str());
            if (x.kind == "solo") { names.add(tr); continue; }
            if (marked >= 12) continue;   // enough to find them
            Marker m;
            m.id = nextId++;
            m.time = juce::jlimit(0.0, std::max(0.0, it.report.durationSec - 0.01), x.position - start);
            m.status = Status::Info;
            m.automatic = true;
            m.check = k.id;
            m.text = (T(k.label).fromFirstOccurrenceOf(": ", false, false) + " · "_u + tr + (itn.isNotEmpty() ? " · "_u + itn : juce::String())).toStdString();
            markers.push_back(m);
            ++marked;
        }
        if (n == 0) continue;
        Check c;
        c.id = k.id; c.label = k.label; c.hint = k.hint; c.status = k.st;
        c.value = (juce::String(k.kind) == "solo" ? names.joinIntoString(", ") : TF(n == 1 ? "{1} item" : "{1} items", n)).toStdString();
        checks.push_back(c);
    }
}

// almost the same audio as another submission of the list: a note (Info) for Bernd, never on the student's sheet
void Library::duplicateFindings(Item& it, std::vector<Check>& checks, std::vector<Marker>& markers) {
    if (studioMode || it.fingerprint.empty()) return;   // studio: versions of one master are meant to be alike
    if (preset >= 0 && presetList[(size_t)preset].isDisabled("dup")) return;
    juce::StringArray alike;
    double best = 0;
    for (auto& o : items) {
        if (o.get() == &it || o->removed || o->state != Item::State::Ready || o->fingerprint.empty()) continue;
        const juce::String a = it.file.getFullPathName(), b = o->file.getFullPathName();
        const juce::String key = a < b ? a + "|" + b : b + "|" + a;
        auto f = dupCache.find(key);
        if (f == dupCache.end()) f = dupCache.emplace(key, a < b ? compareFingerprints(it.fingerprint, o->fingerprint) : compareFingerprints(o->fingerprint, it.fingerprint)).first;
        if (f->second.similarity < dupLimit()) continue;
        alike.add(o->displayName() + " (" + juce::String(juce::roundToInt(f->second.similarity * 100.0)) + " %)");
        best = std::max(best, f->second.similarity);
    }
    if (alike.isEmpty()) return;
    Check c;
    c.id = "dup"; c.status = Status::Info;
    c.label = best >= 0.995 ? N("The same audio as") : N("Almost the same audio as");
    c.value = alike.joinIntoString(", ").toStdString();
    c.hint = N("Listen to both: a copy, or the same material by chance (e.g. the same atmo)? MARK only reports it.");
    checks.push_back(c);
    Marker m;
    m.id = it.nextMarkerId++; m.time = 0.0; m.status = Status::Info; m.automatic = true; m.check = "dup";
    m.text = TF("Almost the same audio as {1}", alike.joinIntoString(", ")).toStdString();
    m.value = best;
    markers.push_back(m);
}

// ---------------------------------------------------------------------------------------------------------------------
// sync against the picture
double Library::dupLimit() const {
    return preset >= 0 ? juce::jlimit(0.80, 1.0, presetList[(size_t)preset].dupPercent / 100.0) : kDuplicateSimilarity;
}

// the picture of a file: the shared reel (exercise video) or its own; the longest readable clip of it
static const ReelClip* syncClip(const std::shared_ptr<Reel>& r) {
    const ReelClip* best = nullptr;
    if (r) for (auto& c : r->clips) if (c.error.isEmpty() && c.info.duration > 0 && (best == nullptr || c.info.duration > best->info.duration)) best = &c;
    return best;
}

void Library::setExerciseVideo(const juce::File& f) {
    if (f == juce::File()) sharedReel.reset();
    else {
        sharedReel = std::make_shared<Reel>();
        addClip(*sharedReel, f, 0.0, 0.0);
        for (auto& c : sharedReel->clips) { c.at = 0.0; c.byTimecode = false; }   // the picture starts with the files
    }
    startSyncAll();
    if (onChange) onChange();
}
juce::File Library::exerciseVideo() const { const ReelClip* c = syncClip(sharedReel); return c ? c->file : juce::File(); }

struct Library::SyncJob final : juce::ThreadPoolJob {
    SyncJob(Library& l, Item& i, juce::File video, double at, juce::File ref, bool refIsGuide, juce::String k, bool withAI)
        : juce::ThreadPoolJob("MARK sync check")   /* i18n: no */, lib(&l), item(&i), alive(l.alive), file(i.file), parts(i.parts), programme(i.dolbyProgramme),
          videoFile(std::move(video)), pictureAt(at), refFile(std::move(ref)), guide(refIsGuide), key(std::move(k)), ai(withAI) {}
    JobStatus runJob() override {
        auto flag = alive; Library* l = lib; Item* it = item;
        std::atomic<bool> stop { false };
        std::thread watch([&] { while (!stop) { if (shouldExit() || !*flag) { stop = true; break; } std::this_thread::sleep_for(std::chrono::milliseconds(100)); } });
        SyncResult res; juce::String note;
        Audio audio; juce::String format, error;
        if (!decodeItem(file, parts, programme, audio, format, error)) note = N("The file could not be read again for the sync check.");
        else {
            // the picture as brightness and change per frame: read once per video
            std::shared_ptr<const PictureTrack> pic;
            if (videoFile != juce::File()) {
                { std::lock_guard<std::mutex> g(l->syncMutex); auto f = l->pictureTracks.find(videoFile.getFullPathName()); if (f != l->pictureTracks.end()) pic = f->second; }
                if (!pic) {
                    auto p = std::make_shared<PictureTrack>(); std::string err;
                    if (readPictureTrack(videoFile.getFullPathName().toStdString(), *p, err, &stop)) { pic = p; std::lock_guard<std::mutex> g(l->syncMutex); l->pictureTracks[videoFile.getFullPathName()] = pic; }
                    else if (!stop) note = juce::String(err);
                }
            }
            // the reference: the preset's reference mix, else the guide track of the exercise video (moved to where the picture sits)
            std::shared_ptr<const Audio> ref;
            if (refFile != juce::File() && !stop) {
                { std::lock_guard<std::mutex> g(l->syncMutex); auto f = l->guideTracks.find(refFile.getFullPathName()); if (f != l->guideTracks.end()) ref = f->second; }
                if (!ref) {
                    auto a = std::make_shared<Audio>(); juce::String fm, er;
                    if (decode(refFile, *a, fm, er)) { ref = a; std::lock_guard<std::mutex> g(l->syncMutex); l->guideTracks[refFile.getFullPathName()] = ref; }
                }
            }
            Audio moved;
            const Audio* refPtr = ref.get();
            if (ref && guide && std::abs(pictureAt) > 1e-6) {
                moved.sampleRate = ref->sampleRate;
                const int64_t shift = (int64_t)std::llround(pictureAt * ref->sampleRate);
                for (auto& c : ref->ch) {
                    std::vector<float> v;
                    if (shift > 0) { v.assign((size_t)shift, 0.0f); v.insert(v.end(), c.begin(), c.end()); }
                    else if ((size_t)(-shift) < c.size()) v.assign(c.begin() + (long)(-shift), c.end());
                    moved.ch.push_back(std::move(v));
                }
                refPtr = &moved;
            }
            if (!stop) res = analyzeSync(audio, pic.get(), pictureAt, refPtr);
            // 5. the recognisers (only when Bernd switched them on for this exercise): what the picture shows, what is heard
            if (ai && pic && !stop) {
                if (!sceneai::available()) res.sceneNote = N("The picture recognition needs macOS 12 or later.");
                else {
                    std::shared_ptr<const std::vector<SceneFrame>> frames;
                    { std::lock_guard<std::mutex> g(l->syncMutex); auto f = l->sceneFrames.find(videoFile.getFullPathName()); if (f != l->sceneFrames.end()) frames = f->second; }
                    std::string err;
                    if (!frames) {
                        auto fr = std::make_shared<std::vector<SceneFrame>>();
                        if (sceneai::pictureLabels(videoFile.getFullPathName().toStdString(), *fr, err, &stop)) { frames = fr; std::lock_guard<std::mutex> g(l->syncMutex); l->sceneFrames[videoFile.getFullPathName()] = frames; }
                    }
                    std::vector<SoundWindow> heard;
                    if (frames && !stop && sceneai::soundLabels(audio, heard, err, &stop)) { res.scene = sceneHints(*frames, heard, pictureAt); res.sceneDone = true; }
                    else if (!stop) res.sceneNote = err;
                }
            }
        }
        stop = true; watch.join();
        if (shouldExit()) return jobHasFinished;
        juce::MessageManager::callAsync([=] {
            if (!*flag) return;
            it->syncRunning = false;
            if (it->syncKey != key) { l->startSync(*it); return; }   // the picture moved meanwhile: once more
            it->sync = res; it->syncNote = note;
            if (it->state == Item::State::Ready) { l->apply(*it); l->computeResult(*it); }
            if (l->onChange) l->onChange();
        });
        return jobHasFinished;
    }
    Library* lib; Item* item;
    std::shared_ptr<std::atomic<bool>> alive;
    juce::File file; juce::Array<juce::File> parts; int programme = 0;
    juce::File videoFile; double pictureAt = 0.0; juce::File refFile; bool guide = false; juce::String key;
    bool ai = false;   // also the recognisers (Preset::syncByAI)
};

void Library::startSync(Item& it) {
    if (it.removed || preset < 0 || !presetList[(size_t)preset].syncCheck || it.state != Item::State::Ready) return;
    const auto reel = sharedReel ? sharedReel : it.reel;
    const ReelClip* clip = syncClip(reel);
    const double fps = clip && clip->info.frameRate > 0 ? clip->info.frameRate : 25.0;
    const double at = clip ? clip->at + (double)reel->offsetFrames / fps : 0.0;
    juce::File ref = referenceFile ? referenceFile() : juce::File();
    if (ref == it.file) ref = juce::File();
    bool guide = false;
    // no reference mix: the guide track of the exercise video (not the submission's own video: that is the same sound)
    if (!ref.existsAsFile() && clip != nullptr && clip->file != it.file) { ref = clip->file; guide = true; }
    if (!ref.existsAsFile()) ref = juce::File();
    const bool ai = presetList[(size_t)preset].syncByAI;
    const juce::String key = (clip ? clip->file.getFullPathName() : juce::String()) + "|" + juce::String(at, 4) + "|" + ref.getFullPathName() + (ai ? "|ai" : "");   // i18n: no (cache key)
    if (key == it.syncKey && (it.sync.done || it.syncRunning)) return;
    it.syncKey = key;
    it.sync = SyncResult(); it.syncNote.clear();
    if (clip == nullptr && ref == juce::File()) { apply(it); computeResult(it); return; }   // nothing to measure against: the finding says so
    if (it.syncRunning) return;   // the running job starts the next one when it ends (the key changed)
    it.syncRunning = true;
    apply(it);
    pool.addJob(new SyncJob(*this, it, clip ? clip->file : juce::File(), at, ref, guide, key, ai), true);
}

void Library::startSyncAll() { for (auto& i : items) if (!i->removed) startSync(*i); }

// what is handed in: the picture and the REAPER session the preset asks for
void Library::materialFindings(Item& it, std::vector<Check>& checks) {
    if (preset < 0) return;
    const Preset& p = presetList[(size_t)preset];
    if (p.material >= 1 && !p.isDisabled("picture")) {
        const bool has = syncClip(sharedReel ? sharedReel : it.reel) != nullptr;
        Check c; c.id = "picture"; c.label = T("Picture").toStdString();
        c.value = (has ? (isVideo(it.file) ? T("the submission's video") : T("the exercise video")) : T("no picture yet")).toStdString();
        c.status = Status::Info;   // a note for Bernd: the exercise video is his to add
        if (!has) c.hint = T("Choose the exercise video on the Start page, or drop a video on the picture window (V).").toStdString();
        checks.push_back(c);
    }
    if (p.material == 2 && !p.isDisabled("session")) {
        Check c; c.id = "session"; c.label = T("REAPER session").toStdString();
        const bool has = it.rpp != nullptr;
        c.value = (has ? it.rppFile.getFileName() : T("not handed in")).toStdString();
        c.status = has ? Status::Pass : Status::Warn;
        if (!has) c.hint = T("The exercise asks for the REAPER session (.rpp) with the audio.").toStdString();
        checks.push_back(c);
    }
}

// the things the recognisers listen for (Scene.cpp's groups), as words for the markers
static juce::String sceneThing(const std::string& group) {
    static const std::map<std::string, const char*> names = {
        { "dog", N("a dog") }, { "cat", N("a cat") }, { "bird", N("a bird") }, { "horse", N("a horse") }, { "cow", N("a cow") }, { "sheep", N("a sheep") },
        { "insect", N("an insect") }, { "car", N("a car") }, { "motorcycle", N("a motorcycle") }, { "bicycle", N("a bicycle") }, { "train", N("a train") },
        { "aircraft", N("an aircraft") }, { "helicopter", N("a helicopter") }, { "boat", N("a boat") }, { "door", N("a door") }, { "glass", N("glass") },
        { "water", N("water") }, { "fire", N("fire") }, { "explosion", N("an explosion") }, { "gun", N("a gun") }, { "clock", N("a clock") },
        { "phone", N("a phone") }, { "bell", N("a bell") }, { "keyboard", N("a keyboard") }, { "baby", N("a baby") }, { "guitar", N("a guitar") },
        { "piano", N("a piano") }, { "drum", N("drums") }, { "violin", N("a violin") }, { "trumpet", N("a brass instrument") }, { "applause", N("an audience") },
        { "footsteps", N("people walking") } };
    auto f = names.find(group);
    return f != names.end() ? T(f->second) : juce::String(group);
}

void Library::syncFindings(Item& it, std::vector<Check>& checks, std::vector<Marker>& markers) {
    if (preset < 0) return;
    const Preset& p = presetList[(size_t)preset];
    if (!p.syncCheck) return;
    auto add = [&](const char* id, const juce::String& label, const juce::String& value, Status s, const juce::String& hint) {
        Check c; c.id = id; c.label = label.toStdString(); c.value = value.toStdString(); c.status = s; c.hint = hint.toStdString();
        checks.push_back(c);
    };
    if (it.syncRunning) { add("sync", T("Sync"), T("checking ..."), Status::Info, {}); return; }
    const SyncResult& r = it.sync;
    if (!r.done) {
        add("sync", T("Sync"), it.syncNote.isNotEmpty() ? T(it.syncNote) : T("nothing to measure against"), Status::Info,
            T("Sync needs the exercise video (Start page, or the picture window V) or a reference mix (Shift A)."));
        return;
    }
    const double fps = r.fps > 0 ? r.fps : 25.0, tol = p.syncTolFrames;
    auto judge = [&](double frames) { const double a = std::abs(frames); return a <= tol + 0.05 ? Status::Pass : a <= 2.0 * tol + 0.05 ? Status::Warn : Status::Fail; };
    auto framesText = [&](double sec) {
        const double f = sec * fps;
        if (std::abs(f) < 0.25) return T("in sync");
        return TF(f > 0 ? "{1} frames late ({2} ms)" : "{1} frames early ({2} ms)", formatNumber(std::abs(f), 1), juce::String(juce::roundToInt(std::abs(sec) * 1000.0)));
    };
    // only the methods Bernd chose for this exercise (Preset::syncBy...)
    // 1. against the reference
    if (r.hasReference && !p.isDisabled("sync")) {
        if (r.offset.found) add("sync", T("Sync to the reference"), framesText(r.offset.seconds), judge(r.offset.seconds * fps),
                                std::abs(r.offset.seconds * fps) <= tol + 0.05 ? juce::String() : T("The whole sound sits off the reference: move it in the session and export again."));
        else add("sync", T("Sync to the reference"), T("not comparable"), Status::Info, T("The submission and the reference share too little sound to measure an offset."));
    }
    // 2. the sync mark
    if (p.isDisabled("syncpop")) {}
    else if (r.popTime >= 0 && r.flashTime >= 0) {
        const double d = r.popTime - r.flashTime;
        add("syncpop", T("Sync mark (2-pop)"), framesText(d), judge(d * fps), std::abs(d * fps) <= tol + 0.05 ? juce::String() : T("The 2-pop does not sit on the flash frame."));
        if (std::abs(d * fps) > tol + 0.05) {
            Marker m; m.id = it.nextMarkerId++; m.time = r.popTime; m.status = judge(d * fps); m.automatic = true; m.check = "syncpop"; m.value = d * fps;
            m.text = TF("2-pop: {1}", framesText(d)).toStdString();
            markers.push_back(m);
        }
    } else if (r.hasPicture && (r.popTime >= 0 || r.flashTime >= 0))
        add("syncpop", T("Sync mark (2-pop)"), r.popTime >= 0 ? T("2-pop found, no flash frame in the picture") : T("flash frame found, no 2-pop in the sound"), Status::Info, {});
    // 3. hints: picture events against transients (never a verdict)
    if (r.hasPicture && r.pairs > 0 && !p.isDisabled("synchint")) {
        juce::String v = TF("{1} of {2} picture events have a transient within one frame", r.inSync, r.pairs);
        if (std::abs(r.commonFrames) >= 1.0) v << " · "_u << TF(r.commonFrames > 0 ? "most come {1} frames late" : "most come {1} frames early", formatNumber(std::abs(r.commonFrames), 0));
        add("synchint", T("Sync hints"), v, Status::Info, T("Hints only: a cut does not need a sound, and a sound does not need a cut. Look at the markers."));
        for (const auto& h : r.hints) {
            if (h.time < 0 || h.time > it.report.durationSec) continue;
            Marker m; m.id = it.nextMarkerId++; m.time = h.time; m.status = Status::Info; m.automatic = true; m.check = "synchint"; m.value = h.frames;
            m.text = TF(h.frames > 0 ? "Sync? The nearest transient comes {1} frames after this picture event" : "Sync? The nearest transient comes {1} frames before this picture event", formatNumber(std::abs(h.frames), 1)).toStdString();
            markers.push_back(m);
        }
    }
    // 4. hints: movement in the picture (a hit, a stop, a start) against transients (never a verdict)
    if (r.hasPicture && !p.isDisabled("synccontent")) {
        const SyncPairs& c = r.content;
        if (c.pairs > 0) {
            juce::String v = TF("{1} of {2} movements in the picture have a transient within one frame", c.inSync, c.pairs);
            if (std::abs(c.commonFrames) >= 1.0) v << " · "_u << TF(c.commonFrames > 0 ? "most come {1} frames late" : "most come {1} frames early", formatNumber(std::abs(c.commonFrames), 0));
            add("synccontent", T("Sync: movement"), v, Status::Info, T("Hints only: MARK compares hits and sudden movements in the picture with the sound. Look at the markers."));
        } else add("synccontent", T("Sync: movement"), T("no clear movement with a sound near it"), Status::Info, {});
        for (const auto& h : c.hints) {
            if (h.time < 0 || h.time > it.report.durationSec) continue;
            Marker m; m.id = it.nextMarkerId++; m.time = h.time; m.status = Status::Info; m.automatic = true; m.check = "synccontent"; m.value = h.frames;
            m.text = TF(h.frames > 0 ? "Sync? The nearest transient comes {1} frames after this movement" : "Sync? The nearest transient comes {1} frames before this movement", formatNumber(std::abs(h.frames), 1)).toStdString();
            markers.push_back(m);
        }
    }
    // 5. hints from the recognisers: the picture shows something that makes a sound, and no fitting sound is heard
    if (r.hasPicture && !p.isDisabled("syncai")) {
        if (!r.sceneDone)
            add("syncai", T("Sync: AI picture"), r.sceneNote.empty() ? T("not checked") : T(r.sceneNote.c_str()), Status::Info, {});
        else {
            add("syncai", T("Sync: AI picture"), r.scene.empty() ? T("the sound fits what the picture shows") : TF("{1} places: the picture shows something without a fitting sound", (int)r.scene.size()),
                Status::Info, T("Hints only: the Mac's recognisers name what they see and hear. A sound may be off screen or left out on purpose."));
            for (const auto& h : r.scene) {
                if (h.start < 0 || h.start > it.report.durationSec) continue;
                Marker m; m.id = it.nextMarkerId++; m.time = h.start; m.status = Status::Info; m.automatic = true; m.check = "syncai"; m.value = h.end - h.start;
                m.text = TF("AI: the picture shows {1} for {2} s, no fitting sound heard", sceneThing(h.group), formatNumber(h.end - h.start, 0)).toStdString();
                markers.push_back(m);
            }
        }
    }
}

void Library::apply(Item& it) {
    it.checks = evaluate(it.report, presetList[(size_t)preset]);
    std::vector<Marker> rppMarks;
    rppFindings(it, it.checks, rppMarks, it.nextMarkerId);
    duplicateFindings(it, it.checks, rppMarks);
    materialFindings(it, it.checks);
    syncFindings(it, it.checks, rppMarks);
    // Bernd's own judgment of a finding wins over the machine's
    for (auto& c : it.checks) {
        auto f = it.checkByHand.find(c.id);
        if (f == it.checkByHand.end()) continue;
        c.machine = c.status; c.byHand = true; c.status = f->second;
    }
    // the findings Bernd ignored go aside: they no longer count for the verdict, the points or the sheets
    it.ignoredList.clear();
    for (auto c = it.checks.begin(); c != it.checks.end();)
        if (it.ignoredChecks.count(c->id)) { it.ignoredList.push_back(*c); c = it.checks.erase(c); } else ++c;
    it.verdict = verdictOf(it.checks);
    std::vector<Marker> keep, oldAutos;
    for (auto& m : it.markers) (m.automatic ? oldAutos : keep).push_back(m);
    auto autos = autoMarkers(it.report, presetList[(size_t)preset], it.nextMarkerId);
    autos.insert(autos.end(), rppMarks.begin(), rppMarks.end());
    // the same automatic marker as before keeps its id, its edited text and "ignored"
    for (auto& m : autos)
        for (const auto& o : oldAutos)
            if (o.check == m.check && std::abs(o.time - m.time) < 0.02) { m.id = o.id; m.ignored = o.ignored; m.edited = o.edited; if (o.edited) m.text = o.text; break; }   // MARK's own text: in the current language
    for (auto& m : autos) if (it.ignoredChecks.count(m.check)) m.ignored = true;   // an ignored finding's markers too
    // the automatic markers Bernd deleted stay away
    autos.erase(std::remove_if(autos.begin(), autos.end(), [&](const Marker& m) {
        for (auto& d : it.deletedAutos) if (d.first == m.check && std::abs(d.second - m.time) < 0.02) return true;
        return false; }), autos.end());
    keep.insert(keep.end(), autos.begin(), autos.end());
    std::stable_sort(keep.begin(), keep.end(), [](const Marker& a, const Marker& b) { return a.time < b.time; });
    it.markers = std::move(keep);
    if (&it == current() && !it.audio) pool.addJob(new Job(*this, it, false, true), true);
}

void Library::resetReview(Item& it, bool withMarkers) {
    it.input = ReviewInput();
    it.comment.clear();
    it.qcChoice = -1;
    it.reviewed = false;
    it.criteriaSeen.clear();
    it.ignoredChecks.clear();
    it.checkByHand.clear();
    if (withMarkers) it.deletedAutos.clear();   // the deleted automatic markers come back
    std::vector<Marker> keep;
    for (auto m : it.markers) {
        if (m.automatic) { m.ignored = false; m.edited = false; keep.push_back(m); }   // its text comes back with apply()
        else if (!withMarkers) { m.ignored = false; keep.push_back(m); }
    }
    for (auto& m : keep) if (m.automatic) m.edited = false;
    it.markers = std::move(keep);
    if (it.state == Item::State::Ready) { apply(it); computeResult(it); }
    reviewChanged(it);
}

void Library::setCheckByHand(Item& it, const std::string& id, bool set, Status s) {
    if (set) it.checkByHand[id] = s; else it.checkByHand.erase(id);
    if (it.state == Item::State::Ready) { apply(it); computeResult(it); }
    reviewChanged(it);
    if (onChange) onChange();
}

void Library::setCheckIgnored(Item& it, const std::string& id, bool ignore) {
    if (ignore) it.ignoredChecks.insert(id); else it.ignoredChecks.erase(id);
    for (auto& m : it.markers) if (m.check == id) m.ignored = ignore;   // back: its markers come back as well
    if (it.state == Item::State::Ready) { apply(it); computeResult(it); }
    reviewChanged(it);
    if (onChange) onChange();
}

void Library::setPreset(int i) {
    if (i < 0 || i >= (int)presetList.size()) return;
    preset = i;
    for (auto& it : items) if (it->state == Item::State::Ready) { apply(*it); computeResult(*it); }
    startSpeechSearch();
    startSyncAll();
    if (onChange) onChange();
}

// a name split into last and first name: "Huber, Lena" (comma: last name before it) or Moodle's "Abramenko Dominika"
// (no comma: the first word is the last name, the rest the first name)
static std::pair<juce::String, juce::String> lastFirst(const juce::String& name) {
    const juce::String n = name.trim();
    if (n.containsChar(',')) return { n.upToFirstOccurrenceOf(",", false, false).trim(), n.fromFirstOccurrenceOf(",", false, false).trim() };
    return { n.upToFirstOccurrenceOf(" ", false, false).trim(), n.fromFirstOccurrenceOf(" ", false, false).trim() };
}

// Moodle writes the folder as "Lena Huber_..." or, at some schools, "Huber Lena_...". The students' own file names
// ("Huber_Lena_Ex3.wav") tell which: the majority decides for the whole list, a file that says it clearly for itself wins.
void Library::decideNameOrder() {
    int votes = 0;
    for (auto& it : items) if (it->moodle.ok) votes += nameOrderVote(it->moodle.fullName, it->file.getFileNameWithoutExtension().toStdString());
    if (votes != 0) lastNameFirst = votes > 0;
    for (auto& it : items) {
        if (!it->moodle.ok) continue;
        const int own = nameOrderVote(it->moodle.fullName, it->file.getFileNameWithoutExtension().toStdString());
        splitName(it->moodle.fullName, it->firstName, it->lastName, own != 0 ? own > 0 : lastNameFirst);
    }
}

void Library::setSortMode(int mode) {
    sortBy = juce::jlimit(0, 4, mode);
    sortItems();
    if (onChange) onChange();
}

// the files by the list's order; the selected file stays selected
void Library::sortItems() {
    Item* cur = current();
    std::stable_sort(items.begin(), items.end(), [this](const std::unique_ptr<Item>& a, const std::unique_ptr<Item>& b) {
        if (sortBy == 0) return a->order < b->order;
        // 1 / 2: last name A-Z / Z-A, 3 / 4: first name A-Z / Z-A (the other name decides a tie)
        auto names = [](const Item& i) { return i.moodle.ok && !i.lastName.empty() ? std::pair<juce::String, juce::String> { juce::String::fromUTF8(i.lastName.c_str()), juce::String::fromUTF8(i.firstName.c_str()) } : lastFirst(i.displayName()); };
        const auto na = names(*a), nb = names(*b);
        const bool byFirst = sortBy >= 3;
        int c = (byFirst ? na.second : na.first).compareIgnoreCase(byFirst ? nb.second : nb.first);
        if (c == 0) c = (byFirst ? na.first : na.second).compareIgnoreCase(byFirst ? nb.first : nb.second);
        if (c == 0) c = a->file.getFileName().compareNatural(b->file.getFileName());
        return sortBy % 2 == 1 ? c < 0 : c > 0;
    });
    for (int i = 0; i < size(); ++i) if (items[(size_t)i].get() == cur) sel = i;
}

int Library::quickIndex() const {
    for (int i = 0; i < (int)presetList.size(); ++i) if (presetList[(size_t)i].quick) return i;
    return 0;
}

void Library::setPresets(std::vector<Preset> p, int index) {
    // the quick selection of the Start page is always there, first in the list
    bool hasQuick = false;
    for (auto& x : p) hasQuick = hasQuick || x.quick;
    if (!hasQuick) {
        Preset q;
        q.name = N("Quick selection");   // shown in MARK's language
        q.quick = true;
        p.insert(p.begin(), q);
        if (index >= 0) ++index;
    }
    if (p.empty()) return;
    // the Start page has no phase tile any more: the correlation check is off in the quick selection (Settings > Presets has it)
    for (auto& x : p)
        if (x.quick && x.quickVersion < 2) { x.quickVersion = 2; if (!x.isDisabled("phase")) x.disabledChecks.push_back("phase"); }
    for (auto& x : p) ensureCriterionIds(x.grading);   // every criterion has its key (the points are kept under it)
    presetList = std::move(p);
    preset = -1;
    setPreset(juce::jlimit(0, (int)presetList.size() - 1, index));
}

void Library::setDefaultTcStart(double sec) {
    defaultStart = std::max(0.0, sec);
    for (auto& it : items) if (it->state == Item::State::Ready) it->tcStart = it->report.tcStartSec > 0 ? it->report.tcStartSec : defaultStart;
    if (onChange) onChange();
}

void Library::setScale(const GradeScale& s) {
    gradeScale = s;
    for (auto& it : items) if (it->state == Item::State::Ready) computeResult(*it);
    if (onChange) onChange();
}

void Library::computeResult(Item& it) {
    const Grading& g = presetList[(size_t)preset].grading;
    alignPoints(g, it.input);   // the points given stay with their criterion (by key), whatever changed in the list
    it.result = mark::computeResult(g, gradeScale, it.checks, it.qc(), it.input);
}

void Library::reviewChanged(Item& it) {
    computeResult(it);
    if (std::find(dirty.begin(), dirty.end(), &it) == dirty.end()) dirty.push_back(&it);
}

void Library::saveDirtyReviews() {
    for (Item* it : dirty) saveReview(*it);
    dirty.clear();
}

// ---- the review on disk: Reviews/<file name>_<hash of the path>.json ----
juce::File Library::reviewFileFor(const Item& it) const {
    const juce::String key = it.file.getFileNameWithoutExtension().retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-").substring(0, 60)   // i18n: no
                           + "_" + juce::String::toHexString(it.file.getFullPathName().hashCode64());
    return reviewsFolderInUse().getChildFile(key + ".json");
}

juce::File Library::reviewsFolderInUse() const {
    return reviewsFolder != juce::File() ? reviewsFolder : appDataFolder().getChildFile("Reviews");
}

void Library::copyReviewsTo(const juce::File& folder) {
    saveDirtyReviews();
    std::vector<std::pair<Item*, juce::File>> old;
    for (auto& it : items) old.push_back({ it.get(), reviewFileFor(*it) });
    reviewsFolder = folder;
    folder.createDirectory();
    for (auto& [it, from] : old) {
        const juce::File to = reviewFileFor(*it);
        if (from.existsAsFile() && from != to) from.copyFileTo(to);
        for (auto& m : it->markers) {   // the voice notes come along
            const juce::File n(juce::String::fromUTF8(m.voiceNote.c_str()));
            if (m.voiceNote.empty() || !n.existsAsFile()) continue;
            const juce::File nn = voiceNoteFile(*it, m.id);
            nn.getParentDirectory().createDirectory();
            if (n != nn && n.copyFileTo(nn)) m.voiceNote = nn.getFullPathName().toStdString();
        }
        if (it->state == Item::State::Ready) reviewChanged(*it);   // written there (also when nothing was saved yet)
    }
    saveDirtyReviews();
}

std::vector<int> Library::openCriteria(const Item& it) const {
    std::vector<int> open;
    if (!it.reviewed || studioMode) return open;
    const Grading& g = presetList[(size_t)preset].grading;
    for (size_t i = 0; i < g.criteria.size(); ++i) {
        const auto& id = g.criteria[i].id;
        if (!it.criteriaSeen.count(id) && !it.input.pointsById.count(id)) open.push_back((int)i);
    }
    return open;
}

int Library::handPointsTouched(const Grading& from, const Grading& to) const {
    int n = 0;
    for (const auto& up : items) { bool t = false; rescaledInput(up->input, from, to, &t); if (t) ++n; }
    return n;
}

void Library::rescaleHandPoints(const Grading& from, const Grading& to) {
    for (auto& up : items) {
        bool t = false;
        ReviewInput in = rescaledInput(up->input, from, to, &t);
        if (!t) continue;
        up->input = in;
        reviewChanged(*up);
    }
    if (onChange) onChange();
}

juce::File Library::voiceNoteFile(const Item& it, int markerId) const {
    const juce::File r = reviewFileFor(it);
    return r.getParentDirectory().getChildFile("Notes").getChildFile(r.getFileNameWithoutExtension() + "_note" + juce::String(markerId).paddedLeft('0', 2) + ".wav");
}

void Library::saveReview(Item& it) {
    auto* o = new juce::DynamicObject();
    o->setProperty("file", it.file.getFullPathName());
    o->setProperty("comment", juce::String::fromUTF8(it.comment.c_str()));
    if (!it.callName.empty()) o->setProperty("callName", juce::String::fromUTF8(it.callName.c_str()));
    o->setProperty("qc", it.qcChoice);
    o->setProperty("lateDays", it.input.lateDays);
    o->setProperty("exercisePoints", it.input.exercisePoints);
    o->setProperty("waiveLate", it.input.waiveLate);
    o->setProperty("reviewed", it.reviewed);
    if (it.reviewed) { juce::Array<juce::var> cs; for (auto& c : it.criteriaSeen) cs.add(juce::String(c)); o->setProperty("criteriaSeen", cs); }
    o->setProperty("dolbyProgramme", it.dolbyProgramme);
    if (it.pictureOff) o->setProperty("pictureOff", true);
    if (!it.deletedAutos.empty()) {
        juce::Array<juce::var> da;
        for (auto& d : it.deletedAutos) { auto* e = new juce::DynamicObject(); e->setProperty("check", juce::String(d.first)); e->setProperty("time", d.second); da.add(juce::var(e)); }
        o->setProperty("deletedMarkers", da);
    }
    if (!it.checkByHand.empty()) {
        auto* bh = new juce::DynamicObject();
        for (auto& e : it.checkByHand) bh->setProperty(juce::Identifier(juce::String(e.first)), (int)e.second);
        o->setProperty("checkByHand", juce::var(bh));
    }
    if (!it.ignoredChecks.empty()) {
        juce::Array<juce::var> ig;
        for (auto& id : it.ignoredChecks) ig.add(juce::String(id));
        o->setProperty("ignoredChecks", ig);
    }
    if (it.rppFile != juce::File()) { o->setProperty("rpp", it.rppFile.getFullPathName()); o->setProperty("rppFrames", it.rppFrames); o->setProperty("rppStart", it.rppStart); }
    if (it.report.me.done) {   // the voice search takes minutes: keep its result
        auto* me = new juce::DynamicObject();
        me->setProperty("regions", it.report.me.regions);
        me->setProperty("voiceSeconds", it.report.me.voiceSeconds);
        me->setProperty("length", it.report.durationSec);
        juce::Array<juce::var> hs;
        for (const auto& h : it.report.me.hits) {
            auto* ho = new juce::DynamicObject();
            ho->setProperty("t0", h.t0); ho->setProperty("t1", h.t1); ho->setProperty("kind", (int)h.kind);
            ho->setProperty("text", juce::String::fromUTF8(h.text.c_str())); ho->setProperty("words", h.words);
            ho->setProperty("confidence", h.confidence); ho->setProperty("vocalDb", h.vocalDb); ho->setProperty("language", juce::String(h.language));
            ho->setProperty("heldShare", h.heldShare); ho->setProperty("maybeSung", h.maybeSung);
            hs.add(juce::var(ho));
        }
        me->setProperty("hits", hs);
        o->setProperty("me", juce::var(me));
    }
    if (it.report.sense.done) {   // the speech check takes minutes too
        auto* so = new juce::DynamicObject();
        so->setProperty("length", it.report.durationSec);
        juce::Array<juce::var> ss;
        for (const auto& x : it.report.sense.sentences) {
            auto* xo = new juce::DynamicObject();
            xo->setProperty("t0", x.t0); xo->setProperty("t1", x.t1); xo->setProperty("text", juce::String::fromUTF8(x.text.c_str()));
            xo->setProperty("language", juce::String(x.language)); xo->setProperty("verdict", (int)x.verdict);
            xo->setProperty("reason", juce::String::fromUTF8(x.reason.c_str())); xo->setProperty("confidence", x.confidence);
            ss.add(juce::var(xo));
        }
        so->setProperty("sentences", ss);
        o->setProperty("sense", juce::var(so));
    }
    if (it.reel && !it.reel->clips.empty()) o->setProperty("picture", it.reel->toVar());
    juce::Array<juce::var> pts;
    alignPoints(presetList[(size_t)preset].grading, it.input);
    for (double p : it.input.points) pts.add(p);
    o->setProperty("points", pts);   // (read by older MARK versions)
    auto* byId = new juce::DynamicObject();   // the points by criterion key: what this version reads
    for (auto& [id, v] : it.input.pointsById) byId->setProperty(juce::Identifier(juce::String(id)), v);
    o->setProperty("pointsById", juce::var(byId));
    juce::Array<juce::var> ms;
    for (const auto& m : it.markers) {
        auto* mo = new juce::DynamicObject();
        mo->setProperty("id", m.id); mo->setProperty("time", m.time); mo->setProperty("end", m.end);
        mo->setProperty("text", juce::String::fromUTF8(m.text.c_str())); mo->setProperty("status", (int)m.status);
        mo->setProperty("automatic", m.automatic); mo->setProperty("ignored", m.ignored); mo->setProperty("check", juce::String(m.check)); mo->setProperty("value", m.value);
        mo->setProperty("edited", m.edited);
        if (!m.voiceNote.empty()) mo->setProperty("voiceNote", juce::String::fromUTF8(m.voiceNote.c_str()));
        ms.add(juce::var(mo));
    }
    o->setProperty("markers", ms);
    const juce::File f = reviewFileFor(it);
    f.getParentDirectory().createDirectory();
    f.replaceWithText(juce::JSON::toString(juce::var(o)));
}

void Library::loadReview(Item& it) {
    juce::File f = reviewFileFor(it);
    if (!f.existsAsFile() && reviewsFolder != juce::File()) {
        // a grading folder: the review of this file from before (in the data folder) comes along the first time
        const juce::File old = appDataFolder().getChildFile("Reviews").getChildFile(f.getFileName());
        if (old.existsAsFile()) {
            f.getParentDirectory().createDirectory();
            old.copyFileTo(f);
            // and its voice notes
            const juce::File oldNotes = old.getParentDirectory().getChildFile("Notes");
            for (const auto& e : juce::RangedDirectoryIterator(oldNotes, false, f.getFileNameWithoutExtension() + "_note*.wav", juce::File::findFiles)) {   // i18n: no
                f.getParentDirectory().getChildFile("Notes").createDirectory();
                e.getFile().copyFileTo(f.getParentDirectory().getChildFile("Notes").getChildFile(e.getFile().getFileName()));
            }
        }
    }
    if (!f.existsAsFile()) return;
    const juce::var v = juce::JSON::parse(f);
    if (!v.isObject()) return;
    it.comment = v["comment"].toString().toStdString();
    it.callName = v["callName"].toString().toStdString();
    it.qcChoice = (int)v["qc"];
    it.input.lateDays = (int)v["lateDays"];
    it.input.exercisePoints = v.hasProperty("exercisePoints") ? (double)v["exercisePoints"] : -1.0;
    it.input.waiveLate = (bool)v["waiveLate"];
    it.reviewed = (bool)v["reviewed"];
    it.criteriaSeen.clear();
    if (auto* cs = v["criteriaSeen"].getArray()) for (auto& c : *cs) it.criteriaSeen.insert(c.toString().toStdString());
    else if (it.reviewed)   // a review from before: the criteria there now count as seen
        for (const auto& c : presetList[(size_t)preset].grading.criteria) it.criteriaSeen.insert(c.id);
    it.pictureOff = (bool)v["pictureOff"];
    it.deletedAutos.clear();
    if (auto* da = v["deletedMarkers"].getArray()) for (auto& e : *da) it.deletedAutos.push_back({ e["check"].toString().toStdString(), (double)e["time"] });
    it.checkByHand.clear();
    if (auto* bh = v["checkByHand"].getDynamicObject())
        for (auto& e : bh->getProperties()) it.checkByHand[e.name.toString().toStdString()] = (Status)juce::jlimit(0, 3, (int)e.value);
    it.ignoredChecks.clear();
    if (auto* ig = v["ignoredChecks"].getArray()) for (auto& x : *ig) it.ignoredChecks.insert(x.toString().toStdString());
    // the REAPER project of an earlier session (a project dropped just now wins)
    if (it.rppFile == juce::File() && v.hasProperty("rpp")) {
        const juce::File r(v["rpp"].toString());
        juce::String err;
        if (r.existsAsFile() && attachRpp(it, r, err)) { it.rppFrames = (int)v["rppFrames"]; it.rppStart = v.hasProperty("rppStart") ? (int)v["rppStart"] : -2; }
    } else if (it.rppFile != juce::File()) reviewChanged(it);
    if (v.hasProperty("dolbyProgramme") && it.report.dolbyE.decoded) {
        const int p = (int)v["dolbyProgramme"];
        if (p != it.dolbyProgramme) {   // the programme Bernd chose last time: decode that one
            it.dolbyProgramme = p;
            it.state = Item::State::Analysing;
            pool.addJob(new Job(*this, it, true, &it == current()), true);
        }
    }
    if (v.hasProperty("picture")) it.reel = Reel::fromVar(v["picture"]);
    // the earlier voice search of this file (same length: same file)
    if (auto me = v["me"]; me.isObject() && std::abs((double)me["length"] - it.report.durationSec) < 0.01 && it.state == Item::State::Ready) {
        MeResult r; r.done = true; r.regions = (int)me["regions"]; r.voiceSeconds = (double)me["voiceSeconds"];
        if (auto* hs = me["hits"].getArray())
            for (auto& h : *hs) {
                SpeechHit x; x.t0 = (double)h["t0"]; x.t1 = (double)h["t1"]; x.kind = (SpeechHit::Kind)(int)h["kind"];
                x.text = h["text"].toString().toStdString(); x.words = (int)h["words"]; x.confidence = (double)h["confidence"];
                x.vocalDb = (double)h["vocalDb"]; x.language = h["language"].toString().toStdString();
                x.heldShare = (double)h["heldShare"]; x.maybeSung = (bool)h["maybeSung"];
                r.hits.push_back(x);
            }
        it.report.me = r;
        apply(it);
    }
    // the earlier speech check of this file (same length: same file)
    if (auto so = v["sense"]; so.isObject() && std::abs((double)so["length"] - it.report.durationSec) < 0.01 && it.state == Item::State::Ready) {
        SenseResult r; r.done = true;
        if (auto* ss = so["sentences"].getArray())
            for (auto& x : *ss) {
                SenseHit h; h.t0 = (double)x["t0"]; h.t1 = (double)x["t1"]; h.text = x["text"].toString().toStdString();
                h.language = x["language"].toString().toStdString(); h.verdict = (SenseHit::Verdict)(int)x["verdict"];
                h.reason = x["reason"].toString().toStdString(); h.confidence = (double)x["confidence"];
                r.sentences.push_back(h);
            }
        it.report.sense = r;
        apply(it);
    }
    it.input.points.clear(); it.input.pointIds.clear(); it.input.pointsById.clear();
    if (auto* byId = v["pointsById"].getDynamicObject()) {
        for (auto& e : byId->getProperties()) it.input.pointsById[e.name.toString().toStdString()] = (double)e.value;
    } else if (auto* a = v["points"].getArray()) {
        for (auto& p : *a) it.input.points.push_back((double)p);   // an older review: by position (c1, c2 ...)
    }
    if (auto* a = v["markers"].getArray()) {
        for (auto& mv : *a) {
            Marker m;
            m.id = (int)mv["id"]; m.time = (double)mv["time"]; m.end = (double)mv["end"];
            m.text = mv["text"].toString().toStdString(); m.status = (Status)(int)mv["status"];
            m.automatic = (bool)mv["automatic"]; m.ignored = (bool)mv["ignored"]; m.check = mv["check"].toString().toStdString(); m.value = (double)mv["value"];
            m.edited = (bool)mv["edited"];
            m.voiceNote = mv["voiceNote"].toString().toStdString();
            if (m.automatic) {
                // the automatic marker of the analysis keeps what Bernd changed (text, ignored)
                for (auto& x : it.markers) if (x.automatic && x.check == m.check && std::abs(x.time - m.time) < 0.02) { x.ignored = m.ignored; x.id = m.id; x.edited = m.edited; x.voiceNote = m.voiceNote; if (m.edited) x.text = m.text; }
            } else it.markers.push_back(m);
            it.nextMarkerId = std::max(it.nextMarkerId, m.id + 1);
        }
        std::stable_sort(it.markers.begin(), it.markers.end(), [](const Marker& x, const Marker& y) { return x.time < y.time; });
    }
}

void Library::handleAsyncUpdate() {}

void Library::waitForAll(int timeoutMs) {
   #if JUCE_MODAL_LOOPS_PERMITTED
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32)timeoutMs;
    while (juce::Time::getMillisecondCounter() < until) {
        bool busy = pool.getNumJobs() > 0;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        if (!busy && pool.getNumJobs() == 0) {
            bool pending = false;
            for (auto& it : items) if (it->state == Item::State::Analysing) pending = true;
            if (auto* c = current()) if (c->state == Item::State::Ready && !c->audio) pending = true;
            if (!pending) return;
        }
    }
   #else
    juce::ignoreUnused(timeoutMs);
   #endif
}

} // namespace mark
