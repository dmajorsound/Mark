#pragma once
// The microphone, for the voice notes at the markers (N) and the dictated feedback (D). A device of its own (the
// default input), opened only while recording, so the player's output stays as it is. Mono: the channels are summed.
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <mutex>
#include <vector>

namespace mark {

class Recorder : private juce::AudioIODeviceCallback {
public:
    ~Recorder() override { stop(); }
    // false (and why) when there is no input device or the system did not allow the microphone
    bool start(juce::String& error);
    // the recording so far ends; returns it (mono, at sampleRate())
    std::vector<float> stop();
    bool isRecording() const { return recording; }
    double sampleRate() const { return rate; }
    double seconds() const;
    float level() const { return peak.load(); }   // the last block's peak, for the meter in the footer

private:
    void audioDeviceIOCallbackWithContext(const float* const* in, int numIn, float* const* out, int numOut, int n,
                                          const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart(juce::AudioIODevice* d) override { rate = d->getCurrentSampleRate(); }
    void audioDeviceStopped() override {}
    std::unique_ptr<juce::AudioDeviceManager> dm;
    mutable std::mutex lock;
    std::vector<float> data;
    double rate = 48000.0;
    bool recording = false;
    std::atomic<float> peak { 0.0f };
};

// a recording as a WAV file (16 bit mono, resampled to 24 kHz: small, clear enough for a voice)
bool writeVoiceWav(const juce::File& f, const std::vector<float>& mono, double rate);

} // namespace mark
