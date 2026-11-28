#include "Player.h"

namespace mark {

Player::Player(bool withDevice) : device(withDevice) {
    if (device) {
        dm.initialiseWithDefaultDevices(0, 2);
        out.setSource(&transport);
        dm.addAudioCallback(&out);
    }
}

Player::~Player() {
    if (device) { dm.removeAudioCallback(&out); out.setSource(nullptr); }
    transport.setSource(nullptr);
}

void Player::setAudio(std::shared_ptr<const Audio> a) {
    if (a == audio) return;
    const double keep = 0.0;
    transport.stop();
    transport.setSource(nullptr);
    source.reset();
    audio = std::move(a);
    manualPos = keep;
    if (!audio || audio->length() == 0) { audio.reset(); buffer.setSize(0, 0); return; }
    // a mono file plays on both sides; 5.1 plays on six outputs (L R C LFE Ls Rs) when the device has them,
    // else as the ITU stereo downmix (centre and surrounds -3 dB, LFE left out)
    const int nc = audio->channels(), n = (int)audio->length();
    int deviceOuts = 2;
    if (device) if (auto* d = dm.getCurrentAudioDevice()) deviceOuts = d->getActiveOutputChannels().countNumberOfSetBits();
    if (nc == 6 && deviceOuts < 6) {
        buffer.setSize(2, n, false, false, false);
        const float k = 0.70710678f;
        const auto& a = audio->ch;
        float* L = buffer.getWritePointer(0); float* R = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i) {
            L[i] = a[0][(size_t)i] + k * a[2][(size_t)i] + k * a[4][(size_t)i];
            R[i] = a[1][(size_t)i] + k * a[2][(size_t)i] + k * a[5][(size_t)i];
        }
        downmixing = true;
    } else {
        const int outCh = nc == 1 ? 2 : nc;
        buffer.setSize(outCh, n, false, false, false);
        for (int c = 0; c < outCh; ++c) buffer.copyFrom(c, 0, audio->ch[(size_t)(nc == 1 ? 0 : c)].data(), n);
        downmixing = false;
    }
    const int outCh = buffer.getNumChannels();
    source = std::make_unique<juce::MemoryAudioSource>(buffer, false, false);
    transport.setSource(source.get(), 0, nullptr, audio->sampleRate, outCh);
}

void Player::play() {
    if (!audio) return;
    if (transport.getCurrentPosition() >= length() - 0.001) transport.setPosition(0.0);
    transport.start();
}
void Player::stop() { transport.stop(); }

double Player::position() const {
    if (!audio) return 0.0;
    return device ? transport.getCurrentPosition() : manualPos;
}
void Player::setPosition(double sec) {
    sec = juce::jlimit(0.0, length(), sec);
    manualPos = sec;
    transport.setPosition(sec);
}
double Player::length() const { return audio ? (double)audio->length() / audio->sampleRate : 0.0; }

} // namespace mark
