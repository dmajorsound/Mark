#include "Recorder.h"
#include "Lang.h"
#include "../speech/Speech.h"

namespace mark {

bool Recorder::start(juce::String& error) {
    stop();
    dm = std::make_unique<juce::AudioDeviceManager>();
    // the default input only, no output: the player keeps its own device
    const juce::String e = dm->initialiseWithDefaultDevices(1, 0);
    auto* dev = dm->getCurrentAudioDevice();
    if (e.isNotEmpty() || dev == nullptr || dev->getActiveInputChannels().countNumberOfSetBits() == 0) {
        error = e.isNotEmpty() ? e : T("No microphone found. Check the input in the system settings (and that MARK may use the microphone).");
        dm.reset();
        return false;
    }
    { std::lock_guard<std::mutex> g(lock); data.clear(); data.reserve((size_t)(dev->getCurrentSampleRate() * 120.0)); }
    rate = dev->getCurrentSampleRate();
    recording = true;
    dm->addAudioCallback(this);
    return true;
}

std::vector<float> Recorder::stop() {
    if (dm) { dm->removeAudioCallback(this); dm->closeAudioDevice(); dm.reset(); }
    recording = false;
    peak = 0.0f;
    std::lock_guard<std::mutex> g(lock);
    std::vector<float> out;
    out.swap(data);
    return out;
}

double Recorder::seconds() const {
    std::lock_guard<std::mutex> g(lock);
    return rate > 0 ? (double)data.size() / rate : 0.0;
}

void Recorder::audioDeviceIOCallbackWithContext(const float* const* in, int numIn, float* const* out, int numOut, int n,
                                                const juce::AudioIODeviceCallbackContext&) {
    for (int c = 0; c < numOut; ++c) if (out[c]) juce::FloatVectorOperations::clear(out[c], n);
    if (!recording || numIn <= 0) return;
    int used = 0;
    for (int c = 0; c < numIn; ++c) if (in[c]) ++used;
    if (used == 0) return;
    float pk = 0.0f;
    std::lock_guard<std::mutex> g(lock);
    for (int i = 0; i < n; ++i) {
        float s = 0.0f;
        for (int c = 0; c < numIn; ++c) if (in[c]) s += in[c][i];
        s /= (float)used;
        pk = std::max(pk, std::abs(s));
        data.push_back(s);
    }
    peak = pk;
}

bool writeVoiceWav(const juce::File& f, const std::vector<float>& mono, double rate) {
    if (mono.empty() || rate <= 0) return false;
    const double outRate = 24000.0;
    std::vector<float> x = std::abs(rate - outRate) < 1.0 ? mono : resample(mono.data(), mono.size(), rate, outRate);
    // a little gain to a peak of -3 dBFS when the recording is quiet (laptop microphones), never louder than that
    float pk = 0.0f;
    for (float v : x) pk = std::max(pk, std::abs(v));
    if (pk > 1e-4f) { const float gn = std::min(8.0f, 0.707f / pk); if (gn > 1.0f) for (auto& v : x) v *= gn; }
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    std::unique_ptr<juce::FileOutputStream> os(f.createOutputStream());
    if (!os) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(os.get(), outRate, 1, 16, {}, 0));
    if (!w) return false;
    os.release();   // the writer owns the stream now
    const float* ch[] = { x.data() };
    return w->writeFromFloatArrays(ch, 1, (int)x.size());
}

} // namespace mark
