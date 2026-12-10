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
    build();
}

void Player::setStereoDownmix(bool on) {
    if (on == forceStereo) return;
    forceStereo = on;
    if (!audio) return;
    const double pos = transport.getCurrentPosition();
    const bool was = transport.isPlaying();
    transport.stop();
    transport.setSource(nullptr);
    source.reset();
    build();
    transport.setPosition(pos);
    if (was) transport.start();
}

// a mono file plays on both sides; 5.1 plays on six outputs (L R C LFE Ls Rs) when the device has them and the
// stereo downmix is not wanted, else as the ITU stereo downmix (centre and surrounds -3 dB, LFE left out).
// 7.1 (L R C LFE Lss Rss Lrs Rrs) and 4.0 (L R C S) fold the same way; other layouts play their first two channels.
void Player::build() {
    const int nc = audio->channels(), n = (int)audio->length();
    int deviceOuts = 2;
    if (device) if (auto* d = dm.getCurrentAudioDevice()) deviceOuts = d->getActiveOutputChannels().countNumberOfSetBits();
    const bool fold = nc > 2 && (forceStereo || deviceOuts < nc);
    const auto& a = audio->ch;
    if (fold) {
        buffer.setSize(2, n, false, false, false);
        const float k = 0.70710678f;
        float* L = buffer.getWritePointer(0); float* R = buffer.getWritePointer(1);
        for (int i = 0; i < n; ++i) {
            const size_t j = (size_t)i;
            if (nc == 6) { L[i] = a[0][j] + k * a[2][j] + k * a[4][j]; R[i] = a[1][j] + k * a[2][j] + k * a[5][j]; }
            else if (nc == 8) { L[i] = a[0][j] + k * (a[2][j] + a[4][j] + a[6][j]); R[i] = a[1][j] + k * (a[2][j] + a[5][j] + a[7][j]); }
            else if (nc == 4) { L[i] = a[0][j] + k * a[2][j] + 0.5f * a[3][j]; R[i] = a[1][j] + k * a[2][j] + 0.5f * a[3][j]; }
            else { L[i] = a[0][j]; R[i] = a[1][j]; }
        }
        downmixing = true;
    } else {
        const int outCh = nc == 1 ? 2 : nc;
        buffer.setSize(outCh, n, false, false, false);
        for (int c = 0; c < outCh; ++c) buffer.copyFrom(c, 0, a[(size_t)(nc == 1 ? 0 : c)].data(), n);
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

void Player::setMonitor(double level, double dimBy) {
    levelDb = juce::jlimit(-60.0, 12.0, level);
    dim = juce::jlimit(-40.0, 0.0, dimBy);
    transport.setGain(levelDb <= -59.9 ? 0.0f : (float)juce::Decibels::decibelsToGain(levelDb + dim));
}

} // namespace mark
