#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct vr_session;
struct WavDecoderState;

// Mono PCM16 at 48 kHz, streamed in real time through vr_session::ingest_pcm.
class WavPlayback {
public:
    WavPlayback();
    ~WavPlayback();

    WavPlayback(const WavPlayback&) = delete;
    WavPlayback& operator=(const WavPlayback&) = delete;

    bool load_path(const std::string& path, std::string& error);
    bool start(vr_session* session);
    void stop();

    void set_audible(bool enabled) noexcept { audible_ = enabled; }

    bool active() const noexcept { return playing_.load(std::memory_order_acquire); }
    bool loaded() const noexcept { return loaded_.load(std::memory_order_acquire); }
    bool paused() const noexcept { return paused_.load(std::memory_order_acquire); }
    void set_paused(bool paused) noexcept { paused_.store(paused, std::memory_order_release); }

    bool seek_fraction(float progress_01, vr_session* session);
    float progress() const noexcept;
    float duration_sec() const noexcept;
    float position_sec() const noexcept;

    void set_loop(bool enabled, float in_01, float out_01);
    void loop_state(bool* enabled, float* in_01, float* out_01) const;

    const std::string& path() const noexcept { return path_; }
    const std::string& display_name() const noexcept { return display_; }

private:
    void run();
    void join_thread();
    bool seek_to_frame(std::uint64_t frame, vr_session* session);

    vr_session* session_ = nullptr;
    std::unique_ptr<WavDecoderState> decoder_;
    std::mutex decoder_mu_;
    std::string path_;
    std::string display_;
    std::thread thread_;
    std::atomic<bool> playing_{false};
    std::atomic<bool> stop_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> loaded_{false};
    std::atomic<std::uint64_t> position_{0};
    std::atomic<std::uint64_t> total_frames_{0};
    std::atomic<std::uint64_t> seek_frame_{UINT64_MAX};
    mutable std::mutex loop_mu_;
    bool loop_enabled_ = false;
    float loop_in_ = 0.f;
    float loop_out_ = 1.f;
    bool audible_ = true;

    void maybe_apply_loop();
    std::uint64_t frame_from_fraction(float t) const;
};

bool load_wav_pcm48_mono(const std::string& path, std::vector<std::int16_t>& out,
                         std::string& error);