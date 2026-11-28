#include "Library.h"
#include "Theme.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>

namespace mark {

static juce::StringArray extensions() { return { "wav", "wave", "bwf", "aif", "aiff", "flac", "mp3", "m4a", "aac", "ogg" }; }

bool Library::canOpen(const juce::File& f) {
    return f.existsAsFile() && extensions().contains(f.getFileExtension().trimCharactersAtStart(".").toLowerCase());
}
bool Library::canOpenOrFolder(const juce::File& f) { return f.isDirectory() || canOpen(f); }

juce::String Library::wildcard() {
    juce::StringArray w; for (auto& e : extensions()) w.add("*." + e);
    return w.joinIntoString(";");
}

Library::Library() : alive(std::make_shared<std::atomic<bool>>(true)) { presetList = Preset::builtIn(); }

Library::~Library() {
    *alive = false;
    pool.removeAllJobs(true, 20000);
}

// ---------------------------------------------------------------------------------------------------------------------
bool Library::decode(const juce::File& f, Audio& out, juce::String& format, juce::String& error) {
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(f));
    if (!rd) { error = "This file cannot be read (unknown or damaged format)."; return false; }
    const int nc = (int)rd->numChannels;
    const juce::int64 n = rd->lengthInSamples;
    if (nc <= 0 || n <= 0) { error = "The file contains no audio."; return false; }
    if (n > (juce::int64)rd->sampleRate * 60 * 60 * 4) { error = "The file is longer than 4 hours."; return false; }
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
        if (!rd->read(dst.data(), nc, pos, len)) { error = "Reading the file failed."; return false; }
    }
    juce::String kind = ext == "aif" || ext == "aiff" ? "AIFF" : ext.toUpperCase();
    if (ext == "wave" || ext == "bwf") kind = "WAV";
    juce::String fmt = kind;
    if (!out.lossy) fmt << (rd->usesFloatingPointData ? " · float "_u : " · PCM "_u) << juce::String(rd->sampleRate / 1000.0, rd->sampleRate == 44100.0 ? 1 : 0) << " kHz " << (int)rd->bitsPerSample << " bit";
    else fmt << " · "_u << juce::String(rd->sampleRate / 1000.0, rd->sampleRate == 44100.0 ? 1 : 0) << " kHz";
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
    for (int c = 0; c < nc; ++c) if (!(nc == 6 && c == 3)) used.push_back(c);   // the LFE is left out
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
        : juce::ThreadPoolJob("MARK analysis"), lib(&l), item(&i), alive(l.alive), file(i.file), doAnalysis(analyse), keep(keepAudio) {}
    JobStatus runJob() override {
        auto audio = std::make_shared<Audio>();
        juce::String format, error;
        const bool ok = decode(file, *audio, format, error);
        Report rep;
        std::shared_ptr<const Peaks> pk;
        std::shared_ptr<const Spectro> sp;
        if (ok && doAnalysis && !shouldExit()) { rep = analyze(*audio); pk = makePeaks(*audio); sp = makeSpectro(*audio); }
        if (shouldExit()) return jobHasFinished;
        auto flag = alive; Library* l = lib; Item* it = item;
        const bool analysed = doAnalysis, keepAudio = keep;
        std::shared_ptr<const Audio> keptAudio = keepAudio ? std::shared_ptr<const Audio>(audio) : nullptr;
        juce::MessageManager::callAsync([=, rep = std::move(rep)]() mutable {
            if (!*flag) return;
            if (!ok) { it->state = Item::State::Failed; it->error = error; }
            else {
                // the audio stays only while this file is still the selected one
                if (keepAudio && l->current() == it) it->audio = keptAudio;
                if (analysed) { it->report = std::move(rep); it->peaks = pk; it->spectro = sp; it->format = format; it->state = Item::State::Ready; l->apply(*it); }
            }
            if (l->onChange) l->onChange();
        });
        return jobHasFinished;
    }
    Library* lib; Item* item;
    std::shared_ptr<std::atomic<bool>> alive;
    juce::File file;
    bool doAnalysis, keep;
};

void Library::add(const juce::Array<juce::File>& dropped) {
    // folders: every audio file in them, also in sub-folders (e.g. an unpacked Moodle download)
    juce::Array<juce::File> files;
    for (const auto& f : dropped) {
        if (f.isDirectory()) {
            for (const auto& e : juce::RangedDirectoryIterator(f, true, "*", juce::File::findFiles))
                if (!e.isHidden() && canOpen(e.getFile())) files.add(e.getFile());
        } else files.add(f);
    }
    for (const auto& f : files) {
        if (!canOpen(f)) continue;
        bool there = false;
        for (auto& it : items) if (it->file == f) there = true;
        if (there) continue;
        auto it = std::make_unique<Item>();
        it->file = f;
        it->state = Item::State::Analysing;
        Item& ref = *it;
        items.push_back(std::move(it));
        if (sel < 0) sel = (int)items.size() - 1;
        pool.addJob(new Job(*this, ref, true, sel == (int)items.size() - 1), true);
    }
    // sorted by file name (students' last names come first in the naming rule)
    Item* cur = current();
    std::stable_sort(items.begin(), items.end(), [](const std::unique_ptr<Item>& a, const std::unique_ptr<Item>& b) {
        return a->file.getFileName().compareNatural(b->file.getFileName()) < 0; });
    for (int i = 0; i < size(); ++i) if (items[(size_t)i].get() == cur) sel = i;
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

void Library::apply(Item& it) {
    it.checks = evaluate(it.report, presetList[(size_t)preset]);
    it.verdict = verdictOf(it.checks);
    std::vector<Marker> keep;
    for (auto& m : it.markers) if (!m.automatic) keep.push_back(m);
    auto autos = autoMarkers(it.report, presetList[(size_t)preset], it.nextMarkerId);
    keep.insert(keep.end(), autos.begin(), autos.end());
    std::stable_sort(keep.begin(), keep.end(), [](const Marker& a, const Marker& b) { return a.time < b.time; });
    it.markers = std::move(keep);
    if (&it == current() && !it.audio) pool.addJob(new Job(*this, it, false, true), true);
}

void Library::setPreset(int i) {
    if (i < 0 || i >= (int)presetList.size()) return;
    preset = i;
    for (auto& it : items) if (it->state == Item::State::Ready) apply(*it);
    if (onChange) onChange();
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
