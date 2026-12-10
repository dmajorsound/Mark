#pragma once
// The player: plays the selected file through the chosen audio device (resampled to the device rate).
#include "../core/Analysis.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <memory>

namespace mark {

class Player {
public:
    explicit Player(bool withDevice);
    ~Player();
    void setAudio(std::shared_ptr<const Audio> a);   // nullptr: nothing to play
    bool hasAudio() const { return audio != nullptr; }
    void play();
    void stop();
    void toggle() { if (isPlaying()) stop(); else play(); }
    bool isPlaying() const { return transport.isPlaying(); }
    double position() const;
    void setPosition(double sec);
    double length() const;
    juce::AudioDeviceManager& devices() { return dm; }
    bool isDownmixing() const { return downmixing; }   // 5.1 heard as the stereo downmix
    // always the stereo downmix for more than two channels (headphones), also on a device with 6 or more outputs
    void setStereoDownmix(bool on);
    bool stereoDownmix() const { return forceStereo; }
    // the listening level in dB (0 = as the file is) and the dim (0, -10 or -20 dB on top). Only what is heard:
    // the files, the meters and every measurement stay as they are
    void setMonitor(double levelDb, double dimDb);
    double monitorDb() const { return levelDb; }
    double dimDb() const { return dim; }
private:
    juce::AudioDeviceManager dm;
    juce::AudioSourcePlayer out;
    juce::AudioTransportSource transport;
    std::unique_ptr<juce::MemoryAudioSource> source;
    juce::AudioBuffer<float> buffer;
    std::shared_ptr<const Audio> audio;
    double levelDb = 0.0, dim = 0.0;
    double manualPos = 0.0;   // (no device: the position is kept here)
    bool device = false, downmixing = false, forceStereo = false;
    void build();   // the play buffer from the audio (as is, or downmixed)
};

} // namespace mark
