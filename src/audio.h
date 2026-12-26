#pragma once

#include "physics.h"

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace pinball {

class SynthAudio {
public:
    SynthAudio();
    ~SynthAudio();

    bool init();
    void shutdown();

    void play(SoundEvent ev);
    void setMuted(bool muted) { muted_.store(muted); }
    bool isMuted() const { return muted_.load(); }
    void toggleMute() { muted_.store(!muted_.load()); }

private:
    enum class WaveType : uint8_t {
        Sine,
        Square,
        Triangle,
        Saw,
        Noise
    };

    struct Voice {
        WaveType wave = WaveType::Sine;
        float freqStart = 440.0f;
        float freqEnd = 440.0f;
        float duration = 0.1f;
        float elapsed = 0.0f;
        float delay = 0.0f;
        float volume = 0.25f;
        float phase = 0.0f;
        bool active = false;
    };

    void addTone(WaveType wave, float f0, float f1, float dur, float vol, float delay = 0.0f);
    void renderBuffer(int16_t* dst, int frames);
    void audioThreadProc();

    std::atomic<bool> running_{false};
    std::atomic<bool> muted_{false};
    std::mutex voiceMutex_;
    std::vector<Voice> voices_;
    std::thread thread_;
    void* waveOutHandle_ = nullptr;
    uint32_t noiseState_ = 0x13579BDFu;
};

} // namespace pinball
