#include "audio.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pinball {

namespace {
constexpr int SAMPLE_RATE = 44100;
constexpr int BUFFER_FRAMES = 512; // ~11.6 ms low-latency streaming chunk
constexpr int NUM_BUFFERS = 4;
constexpr float TWO_PI = 6.28318530717958647692f;
} // namespace

SynthAudio::SynthAudio() {
    voices_.reserve(48);
}

SynthAudio::~SynthAudio() {
    shutdown();
}

bool SynthAudio::init() {
    if (running_.load()) return true;

    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 1;
    wfx.nSamplesPerSec = SAMPLE_RATE;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = wfx.nChannels * (wfx.wBitsPerSample / 8);
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

    HWAVEOUT hwo = nullptr;
    MMRESULT res = waveOutOpen(&hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL);
    if (res != MMSYSERR_NOERROR || !hwo) {
        waveOutHandle_ = nullptr;
        return false;
    }

    waveOutHandle_ = hwo;
    running_.store(true);
    thread_ = std::thread(&SynthAudio::audioThreadProc, this);
    return true;
}

void SynthAudio::shutdown() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) {
        thread_.join();
    }
    if (waveOutHandle_) {
        HWAVEOUT hwo = static_cast<HWAVEOUT>(waveOutHandle_);
        waveOutReset(hwo);
        waveOutClose(hwo);
        waveOutHandle_ = nullptr;
    }
}

void SynthAudio::addTone(WaveType wave, float f0, float f1, float dur, float vol, float delay) {
    if (voices_.size() >= 48) {
        // Reclaim oldest inactive or shortest remaining voice
        for (auto& v : voices_) {
            if (!v.active) {
                v = Voice{wave, f0, f1, dur, 0.0f, delay, vol, 0.0f, true};
                return;
            }
        }
        voices_[0] = Voice{wave, f0, f1, dur, 0.0f, delay, vol, 0.0f, true};
        return;
    }
    voices_.push_back(Voice{wave, f0, f1, dur, 0.0f, delay, vol, 0.0f, true});
}

void SynthAudio::play(SoundEvent ev) {
    if (muted_.load() || !running_.load()) return;

    std::lock_guard<std::mutex> lock(voiceMutex_);
    switch (ev) {
        case SoundEvent::FlipperUp:
            addTone(WaveType::Noise, 800.0f, 300.0f, 0.025f, 0.22f);
            addTone(WaveType::Triangle, 190.0f, 440.0f, 0.055f, 0.26f);
            break;
        case SoundEvent::FlipperDown:
            addTone(WaveType::Triangle, 240.0f, 110.0f, 0.045f, 0.14f);
            break;
        case SoundEvent::BumperHit:
            addTone(WaveType::Square, 620.0f, 1280.0f, 0.075f, 0.22f);
            addTone(WaveType::Sine, 310.0f, 150.0f, 0.11f, 0.28f);
            break;
        case SoundEvent::SlingshotHit:
            addTone(WaveType::Saw, 880.0f, 320.0f, 0.09f, 0.22f);
            addTone(WaveType::Noise, 1000.0f, 500.0f, 0.04f, 0.16f);
            break;
        case SoundEvent::WallHit:
            addTone(WaveType::Triangle, 175.0f, 95.0f, 0.035f, 0.12f);
            break;
        case SoundEvent::TargetHit:
            addTone(WaveType::Square, 740.0f, 1100.0f, 0.08f, 0.20f);
            addTone(WaveType::Sine, 1480.0f, 1200.0f, 0.09f, 0.15f, 0.03f);
            break;
        case SoundEvent::TargetBankClear:
            addTone(WaveType::Square, 523.25f, 523.25f, 0.10f, 0.20f, 0.00f);
            addTone(WaveType::Square, 659.25f, 659.25f, 0.10f, 0.20f, 0.08f);
            addTone(WaveType::Square, 783.99f, 783.99f, 0.10f, 0.20f, 0.16f);
            addTone(WaveType::Square, 1046.5f, 1046.5f, 0.22f, 0.24f, 0.24f);
            break;
        case SoundEvent::RolloverHit:
            addTone(WaveType::Sine, 987.77f, 1318.5f, 0.085f, 0.20f);
            break;
        case SoundEvent::MultiplierUp:
            addTone(WaveType::Triangle, 440.0f, 440.0f, 0.09f, 0.22f, 0.00f);
            addTone(WaveType::Triangle, 554.37f, 554.37f, 0.09f, 0.22f, 0.07f);
            addTone(WaveType::Triangle, 659.25f, 659.25f, 0.09f, 0.22f, 0.14f);
            addTone(WaveType::Square, 880.0f, 1174.66f, 0.22f, 0.20f, 0.21f);
            break;
        case SoundEvent::PlungerLaunch:
            addTone(WaveType::Saw, 130.0f, 680.0f, 0.20f, 0.24f);
            addTone(WaveType::Noise, 600.0f, 1400.0f, 0.14f, 0.16f);
            break;
        case SoundEvent::RampEnter:
            addTone(WaveType::Saw, 320.0f, 1280.0f, 0.28f, 0.20f);
            addTone(WaveType::Sine, 640.0f, 1920.0f, 0.30f, 0.18f, 0.05f);
            break;
        case SoundEvent::RampComplete:
            addTone(WaveType::Square, 587.33f, 587.33f, 0.09f, 0.18f, 0.00f);
            addTone(WaveType::Square, 739.99f, 739.99f, 0.09f, 0.18f, 0.07f);
            addTone(WaveType::Square, 880.00f, 880.00f, 0.09f, 0.18f, 0.14f);
            addTone(WaveType::Square, 1174.66f, 1174.66f, 0.24f, 0.22f, 0.21f);
            break;
        case SoundEvent::WormholeCapture:
            addTone(WaveType::Sine, 920.0f, 220.0f, 0.32f, 0.24f);
            addTone(WaveType::Triangle, 460.0f, 180.0f, 0.36f, 0.20f, 0.05f);
            break;
        case SoundEvent::WormholeEject:
            addTone(WaveType::Saw, 210.0f, 1120.0f, 0.18f, 0.24f);
            addTone(WaveType::Noise, 900.0f, 300.0f, 0.10f, 0.18f);
            break;
        case SoundEvent::KickbackFire:
            addTone(WaveType::Saw, 260.0f, 1480.0f, 0.22f, 0.26f);
            addTone(WaveType::Noise, 1200.0f, 400.0f, 0.12f, 0.20f);
            break;
        case SoundEvent::BallSaved:
            addTone(WaveType::Triangle, 523.25f, 783.99f, 0.14f, 0.22f, 0.00f);
            addTone(WaveType::Triangle, 783.99f, 1046.5f, 0.18f, 0.24f, 0.12f);
            addTone(WaveType::Sine, 1046.5f, 1567.98f, 0.26f, 0.22f, 0.26f);
            break;
        case SoundEvent::GravityPostHit:
            addTone(WaveType::Sine, 500.0f, 960.0f, 0.10f, 0.22f);
            break;
        case SoundEvent::Nudge:
            addTone(WaveType::Noise, 250.0f, 80.0f, 0.08f, 0.22f);
            addTone(WaveType::Triangle, 120.0f, 55.0f, 0.09f, 0.26f);
            break;
        case SoundEvent::TiltWarning:
            addTone(WaveType::Square, 220.0f, 190.0f, 0.14f, 0.24f);
            addTone(WaveType::Square, 220.0f, 190.0f, 0.14f, 0.24f, 0.18f);
            break;
        case SoundEvent::TiltLocked:
            addTone(WaveType::Saw, 165.0f, 92.0f, 0.45f, 0.30f);
            addTone(WaveType::Square, 110.0f, 70.0f, 0.45f, 0.22f, 0.05f);
            break;
        case SoundEvent::BallDrain:
            addTone(WaveType::Saw, 420.0f, 110.0f, 0.38f, 0.22f);
            addTone(WaveType::Triangle, 280.0f, 75.0f, 0.44f, 0.22f, 0.10f);
            break;
        case SoundEvent::GameOver:
            addTone(WaveType::Saw, 392.00f, 370.00f, 0.22f, 0.22f, 0.00f);
            addTone(WaveType::Saw, 349.23f, 330.00f, 0.22f, 0.22f, 0.24f);
            addTone(WaveType::Saw, 311.13f, 293.66f, 0.22f, 0.22f, 0.48f);
            addTone(WaveType::Saw, 261.63f, 130.81f, 0.55f, 0.26f, 0.72f);
            break;
        case SoundEvent::NewGame:
            addTone(WaveType::Square, 392.00f, 392.00f, 0.09f, 0.18f, 0.00f);
            addTone(WaveType::Square, 523.25f, 523.25f, 0.09f, 0.18f, 0.09f);
            addTone(WaveType::Square, 659.25f, 659.25f, 0.09f, 0.18f, 0.18f);
            addTone(WaveType::Square, 783.99f, 1046.5f, 0.26f, 0.22f, 0.27f);
            break;
    }
}

void SynthAudio::renderBuffer(int16_t* dst, int frames) {
    const float invSr = 1.0f / static_cast<float>(SAMPLE_RATE);

    std::lock_guard<std::mutex> lock(voiceMutex_);
    for (int i = 0; i < frames; ++i) {
        float mix = 0.0f;

        for (auto& v : voices_) {
            if (!v.active) continue;
            if (v.delay > 0.0f) {
                v.delay -= invSr;
                continue;
            }
            if (v.elapsed >= v.duration) {
                v.active = false;
                continue;
            }

            float t = v.elapsed / std::max(v.duration, 1e-4f);
            float freq = v.freqStart + (v.freqEnd - v.freqStart) * t;
            // Smooth attack (first 5%) and exponential decay envelope
            float env = (t < 0.05f) ? (t / 0.05f) : (1.0f - (t - 0.05f) / 0.95f);
            env = env * env;

            float sample = 0.0f;
            switch (v.wave) {
                case WaveType::Sine:
                    sample = std::sin(v.phase);
                    break;
                case WaveType::Square:
                    sample = (v.phase < 3.14159265f) ? 1.0f : -1.0f;
                    break;
                case WaveType::Triangle:
                    sample = 1.0f - 4.0f * std::fabs(std::fmod(v.phase / TWO_PI + 0.25f, 1.0f) - 0.5f);
                    break;
                case WaveType::Saw:
                    sample = 2.0f * (v.phase / TWO_PI) - 1.0f;
                    break;
                case WaveType::Noise: {
                    uint32_t x = noiseState_;
                    x ^= x << 13;
                    x ^= x >> 17;
                    x ^= x << 5;
                    noiseState_ = x ? x : 0x13579BDFu;
                    sample = (static_cast<float>(noiseState_ & 0xFFFFu) / 32768.0f) - 1.0f;
                    break;
                }
            }

            v.phase += TWO_PI * freq * invSr;
            if (v.phase >= TWO_PI) v.phase -= TWO_PI;
            v.elapsed += invSr;
            mix += sample * env * v.volume;
        }

        // Soft clip limiter to avoid harsh digital distortion
        mix = std::tanh(mix);
        if (muted_.load()) mix = 0.0f;
        dst[i] = static_cast<int16_t>(std::max(-32767.0f, std::min(32767.0f, mix * 28000.0f)));
    }
}

void SynthAudio::audioThreadProc() {
    HWAVEOUT hwo = static_cast<HWAVEOUT>(waveOutHandle_);
    std::vector<std::vector<int16_t>> buffers(NUM_BUFFERS, std::vector<int16_t>(BUFFER_FRAMES, 0));
    std::vector<WAVEHDR> headers(NUM_BUFFERS);

    for (int i = 0; i < NUM_BUFFERS; ++i) {
        std::memset(&headers[i], 0, sizeof(WAVEHDR));
        headers[i].lpData = reinterpret_cast<LPSTR>(buffers[i].data());
        headers[i].dwBufferLength = static_cast<DWORD>(BUFFER_FRAMES * sizeof(int16_t));
        waveOutPrepareHeader(hwo, &headers[i], sizeof(WAVEHDR));
        renderBuffer(buffers[i].data(), BUFFER_FRAMES);
        waveOutWrite(hwo, &headers[i], sizeof(WAVEHDR));
    }

    while (running_.load()) {
        bool wroteAny = false;
        for (int i = 0; i < NUM_BUFFERS; ++i) {
            if (headers[i].dwFlags & WHDR_DONE) {
                renderBuffer(buffers[i].data(), BUFFER_FRAMES);
                waveOutWrite(hwo, &headers[i], sizeof(WAVEHDR));
                wroteAny = true;
            }
        }
        if (!wroteAny) {
            Sleep(4);
        }
    }

    waveOutReset(hwo);
    for (int i = 0; i < NUM_BUFFERS; ++i) {
        waveOutUnprepareHeader(hwo, &headers[i], sizeof(WAVEHDR));
    }
}

} // namespace pinball
