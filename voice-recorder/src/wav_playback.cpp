#include "wav_playback.hpp"

#include "session_playback.h"

#include "pm/audio/devices.hpp"
#include "miniaudio.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <limits>
#include <mutex>
#include <thread>

struct WavDecoderState {
    ma_decoder decoder{};
    bool open = false;
    ma_uint64 total_frames = 0;

    ~WavDecoderState()
    {
        close();
    }

    void close()
    {
        if (open) {
            ma_decoder_uninit(&decoder);
            open = false;
        }
        total_frames = 0;
    }
};

namespace {

constexpr std::uint32_t k_rate = 48000;
constexpr ma_uint64 k_max_frames = static_cast<ma_uint64>(k_rate) * 60 * 30;

bool probe_wav(const std::string& path, ma_uint64* out_frames, std::string& error)
{
    if (out_frames)
        *out_frames = 0;
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_s16, 1, k_rate);
    ma_decoder decoder{};
    if (ma_decoder_init_file(path.c_str(), &cfg, &decoder) != MA_SUCCESS) {
        error = "cannot open wav";
        return false;
    }
    ma_uint64 frames = 0;
    const ma_result len_rc = ma_decoder_get_length_in_pcm_frames(&decoder, &frames);
    ma_decoder_uninit(&decoder);
    if (len_rc != MA_SUCCESS || frames == 0) {
        error = "empty or length unknown wav";
        return false;
    }
    if (frames > k_max_frames) {
        error = "wav too long (max 30 min at 48 kHz)";
        return false;
    }
    if (out_frames)
        *out_frames = frames;
    return true;
}

bool open_decoder_at(const std::string& path, WavDecoderState& state, ma_uint64 at_frame,
                     std::string& error)
{
    state.close();
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_s16, 1, k_rate);
    if (ma_decoder_init_file(path.c_str(), &cfg, &state.decoder) != MA_SUCCESS) {
        error = "cannot open wav";
        return false;
    }
    state.open = true;
    ma_uint64 frames = 0;
    if (ma_decoder_get_length_in_pcm_frames(&state.decoder, &frames) != MA_SUCCESS
        || frames == 0) {
        state.close();
        error = "empty wav";
        return false;
    }
    if (frames > k_max_frames) {
        state.close();
        error = "wav too long (max 30 min at 48 kHz)";
        return false;
    }
    state.total_frames = frames;
    if (at_frame > 0) {
        if (at_frame >= frames)
            at_frame = frames - 1;
        if (ma_decoder_seek_to_pcm_frame(&state.decoder, at_frame) != MA_SUCCESS) {
            state.close();
            error = "seek failed";
            return false;
        }
    }
    return true;
}

} // namespace

bool load_wav_pcm48_mono(const std::string& path, std::vector<std::int16_t>& out,
                         std::string& error)
{
    ma_uint64 frames = 0;
    if (!probe_wav(path, &frames, error))
        return false;
    out.clear();
    (void)frames;
    return true;
}

WavPlayback::WavPlayback() : decoder_(std::make_unique<WavDecoderState>()) {}

WavPlayback::~WavPlayback()
{
    stop();
}

void WavPlayback::join_thread()
{
    stop_.store(true, std::memory_order_release);
    if (thread_.joinable())
        thread_.join();
    stop_.store(false, std::memory_order_release);
}

bool WavPlayback::seek_to_frame(std::uint64_t frame, vr_session* session)
{
    if (path_.empty() || !decoder_)
        return false;
    std::string error;
    std::lock_guard lock(decoder_mu_);
    join_thread();
    if (!open_decoder_at(path_, *decoder_, frame, error))
        return false;
    position_.store(frame, std::memory_order_relaxed);
    if (session)
        vr_session_on_playback_seek(session, frame);
    return true;
}

bool WavPlayback::seek_fraction(float progress_01, vr_session* session)
{
    if (!loaded_.load(std::memory_order_acquire))
        return false;
    if (progress_01 < 0.f)
        progress_01 = 0.f;
    if (progress_01 > 1.f)
        progress_01 = 1.f;
    const ma_uint64 total = total_frames_.load(std::memory_order_relaxed);
    if (total == 0)
        return false;
    const ma_uint64 frame =
        static_cast<ma_uint64>(static_cast<double>(total - 1) * static_cast<double>(progress_01));
    if (playing_.load(std::memory_order_acquire) && thread_.joinable()) {
        seek_frame_.store(frame, std::memory_order_release);
        return true;
    }
    if (!seek_to_frame(frame, session))
        return false;
    session_ = session;
    playing_.store(true, std::memory_order_release);
    stop_.store(false, std::memory_order_release);
    paused_.store(false, std::memory_order_release);
    try {
        thread_ = std::thread([this] { run(); });
    } catch (...) {
        playing_.store(false, std::memory_order_release);
        return false;
    }
    return true;
}

bool WavPlayback::load_path(const std::string& path, std::string& error)
{
    stop();
    ma_uint64 frames = 0;
    if (!probe_wav(path, &frames, error))
        return false;
    path_ = path;
    display_ = std::filesystem::path(path).filename().string();
    total_frames_.store(frames, std::memory_order_relaxed);
    position_.store(0, std::memory_order_relaxed);
    set_loop(false, 0.f, 1.f);
    loaded_.store(true, std::memory_order_release);
    return true;
}

bool WavPlayback::start(vr_session* session)
{
    if (!session || path_.empty() || playing_.load())
        return false;
    join_thread();
    session_ = session;
    paused_.store(false, std::memory_order_release);
    position_.store(0, std::memory_order_relaxed);
    std::string error;
  {
        std::lock_guard lock(decoder_mu_);
        if (!open_decoder_at(path_, *decoder_, 0, error))
            return false;
    }
    (void)audible_;
    playing_.store(true, std::memory_order_release);
    stop_.store(false, std::memory_order_release);
    try {
        thread_ = std::thread([this] { run(); });
    } catch (...) {
        playing_.store(false, std::memory_order_release);
        std::lock_guard lock(decoder_mu_);
        decoder_->close();
        session_ = nullptr;
        return false;
    }
    return true;
}

void WavPlayback::stop()
{
    pm::audio::stop_sound_file();
    join_thread();
    playing_.store(false, std::memory_order_release);
    paused_.store(false, std::memory_order_release);
    {
        std::lock_guard lock(decoder_mu_);
        if (decoder_)
            decoder_->close();
    }
    session_ = nullptr;
}

float WavPlayback::duration_sec() const noexcept
{
    const ma_uint64 total = total_frames_.load(std::memory_order_relaxed);
    return static_cast<float>(total) / static_cast<float>(k_rate);
}

float WavPlayback::position_sec() const noexcept
{
    const ma_uint64 pos = position_.load(std::memory_order_relaxed);
    return static_cast<float>(pos) / static_cast<float>(k_rate);
}

void WavPlayback::set_loop(bool enabled, float in_01, float out_01)
{
    if (in_01 < 0.f)
        in_01 = 0.f;
    if (out_01 > 1.f)
        out_01 = 1.f;
    if (out_01 < in_01)
        out_01 = in_01;
    std::lock_guard lock(loop_mu_);
    loop_enabled_ = enabled;
    loop_in_ = in_01;
    loop_out_ = out_01;
}

void WavPlayback::loop_state(bool* enabled, float* in_01, float* out_01) const
{
    std::lock_guard lock(loop_mu_);
    if (enabled)
        *enabled = loop_enabled_;
    if (in_01)
        *in_01 = loop_in_;
    if (out_01)
        *out_01 = loop_out_;
}

std::uint64_t WavPlayback::frame_from_fraction(float t) const
{
    const ma_uint64 total = total_frames_.load(std::memory_order_relaxed);
    if (total <= 1)
        return 0;
    if (t < 0.f)
        t = 0.f;
    if (t > 1.f)
        t = 1.f;
    return static_cast<std::uint64_t>(static_cast<double>(total - 1) * static_cast<double>(t));
}

void WavPlayback::maybe_apply_loop()
{
    bool enabled = false;
    float in_01 = 0.f;
    float out_01 = 1.f;
    {
        std::lock_guard lock(loop_mu_);
        enabled = loop_enabled_;
        in_01 = loop_in_;
        out_01 = loop_out_;
    }
    if (!enabled || out_01 <= in_01 + 0.0001f)
        return;
    const std::uint64_t start = frame_from_fraction(in_01);
    const std::uint64_t end = frame_from_fraction(out_01);
    const std::uint64_t pos = position_.load(std::memory_order_relaxed);
    if (pos >= end)
        seek_frame_.store(start, std::memory_order_release);
}

float WavPlayback::progress() const noexcept
{
    const ma_uint64 total = total_frames_.load(std::memory_order_relaxed);
    if (total == 0)
        return 0.f;
    return static_cast<float>(position_.load(std::memory_order_relaxed))
           / static_cast<float>(total);
}

void WavPlayback::run()
{
    if (!session_ || !decoder_)
        return;
    constexpr ma_uint64 k_chunk = 960;
    std::vector<std::int16_t> chunk(static_cast<std::size_t>(k_chunk));
    auto next_wake = std::chrono::steady_clock::now();
    while (!stop_.load(std::memory_order_acquire)) {
        if (paused_.load(std::memory_order_acquire)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }
        const ma_uint64 pending = seek_frame_.exchange(UINT64_MAX, std::memory_order_acq_rel);
        if (pending != UINT64_MAX) {
            std::lock_guard lock(decoder_mu_);
            if (decoder_->open) {
                ma_decoder_seek_to_pcm_frame(&decoder_->decoder, pending);
                position_.store(pending, std::memory_order_relaxed);
                vr_session_on_playback_seek(session_, pending);
            }
            next_wake = std::chrono::steady_clock::now();
        }
        ma_uint64 got = 0;
        ma_result read = MA_ERROR;
        {
            std::lock_guard lock(decoder_mu_);
            if (!decoder_->open)
                break;
            read = ma_decoder_read_pcm_frames(&decoder_->decoder, chunk.data(), k_chunk, &got);
        }
        if (got == 0) {
            if (read != MA_SUCCESS && read != MA_AT_END)
                break;
            bool loop_restart = false;
            {
                std::lock_guard lock(loop_mu_);
                loop_restart =
                    loop_enabled_ && loop_out_ > loop_in_ + 0.0001f;
            }
            if (loop_restart) {
                float in_01 = 0.f;
                {
                    std::lock_guard lock(loop_mu_);
                    in_01 = loop_in_;
                }
                seek_frame_.store(frame_from_fraction(in_01), std::memory_order_release);
                continue;
            }
            break;
        }
        vr_session_ingest_pcm(session_, chunk.data(), static_cast<std::size_t>(got));
        position_.fetch_add(got, std::memory_order_relaxed);
        maybe_apply_loop();
        double speed = static_cast<double>(vr_session_playback_speed(session_));
        if (!std::isfinite(speed) || speed <= 0.0)
            speed = 1.0;
        const double chunk_us =
            1e6 * static_cast<double>(got) / (static_cast<double>(k_rate) * speed);
        next_wake += std::chrono::microseconds(static_cast<std::int64_t>(chunk_us));
        const auto now = std::chrono::steady_clock::now();
        if (next_wake > now)
            std::this_thread::sleep_until(next_wake);
        else
            next_wake = now;
        if (read == MA_AT_END)
            break;
    }
    {
        std::lock_guard lock(decoder_mu_);
        if (decoder_)
            decoder_->close();
    }
    playing_.store(false, std::memory_order_release);
    vr_session_playback_finished(session_);
}