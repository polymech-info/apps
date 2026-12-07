#include "session.h"

#include "analysis_session.hpp"
#include "session_playback.h"
#include "wav_playback.hpp"

#include "pm/audio/devices.hpp"
#include "pm/audio/listen/pcm_listen.hpp"
#include "pm/audio/pcm_record.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace {

constexpr uint32_t k_rate = 48000;
constexpr uint16_t k_channels = 1;
constexpr uint32_t k_history_interval_samples = k_rate / 30;

void measure_levels(const int16_t *pcm, size_t n, float &peak, float &rms) {
    peak = 0;
    rms = 0;
    if (!pcm || n == 0) return;

    uint64_t sum = 0;
    int max_abs = 0;
    for (size_t i = 0; i < n; ++i) {
        const int sample = pcm[i];
        const int mag = sample < 0 ? -sample : sample;
        if (mag > max_abs) max_abs = mag;
        sum += static_cast<uint64_t>(static_cast<int64_t>(sample) * sample);
    }
    peak = static_cast<float>(max_abs) / 32768.f;
    rms = static_cast<float>(std::sqrt(static_cast<double>(sum) / static_cast<double>(n))) / 32768.f;
}

std::string take_path() {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories("recordings", ec);
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        now.time_since_epoch())
                        .count()
                    % 1000;
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &tt);
#else
    localtime_r(&tt, &local);
#endif
    char name[80];
    std::snprintf(name, sizeof name, "take-%04d%02d%02d-%02d%02d%02d-%03d.wav",
                  local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour,
                  local.tm_min, local.tm_sec, static_cast<int>(ms));
    return (fs::path("recordings") / name).string();
}

struct DeviceList {
    std::vector<std::string> names;
    std::vector<const char *> ptrs;

    void set(std::vector<pm::audio::DeviceInfo> devices) {
        names.clear();
        names.reserve(devices.size());
        for (auto &device : devices) names.push_back(std::move(device.name));
        ptrs.clear();
        ptrs.reserve(names.size());
        for (const auto &name : names) ptrs.push_back(name.c_str());
    }
};

struct RecordingIndex {
    std::vector<std::string> names;
    std::vector<std::string> paths;
    std::vector<const char *> ptrs;

    void refresh() {
        namespace fs = std::filesystem;
        names.clear();
        paths.clear();
        ptrs.clear();
        const fs::path dir = "recordings";
        std::error_code ec;
        if (!fs::exists(dir, ec))
            return;
        std::vector<fs::directory_entry> entries;
        for (const auto &entry : fs::directory_iterator(dir, ec)) {
            if (ec || !entry.is_regular_file())
                continue;
            auto ext = entry.path().extension().string();
            for (auto &ch : ext) {
                if (ch >= 'A' && ch <= 'Z')
                    ch = static_cast<char>(ch - 'A' + 'a');
            }
            if (ext != ".wav")
                continue;
            entries.push_back(entry);
        }
        std::sort(entries.begin(), entries.end(), [](const fs::directory_entry &a, const fs::directory_entry &b) {
            std::error_code ia, ib;
            const auto ta = a.last_write_time(ia);
            const auto tb = b.last_write_time(ib);
            if (ia || ib)
                return a.path().filename().string() > b.path().filename().string();
            return ta > tb;
        });
        names.reserve(entries.size());
        paths.reserve(entries.size());
        for (const auto &entry : entries) {
            paths.push_back(entry.path().string());
            names.push_back(entry.path().filename().string());
        }
        ptrs.reserve(names.size());
        for (const auto &name : names)
            ptrs.push_back(name.c_str());
    }
};

} // namespace

struct vr_session {
    DeviceList mics;
    DeviceList loops;
    pm::audio::AudioInput mic;
    pm::audio::DesktopAudioCapture desktop;
    pm::audio::PcmRecordBuffer buffer;
    AnalysisSession analysis;
    RecordingIndex recordings;
    WavPlayback playback;

    std::mutex io;
    std::atomic<bool> active{false};
    bool recording = false;
    bool loopback = false;
    bool playback_mode = false;
    struct Levels {
        float peak = 0;
        float rms = 0;
        float history[VR_HISTORY]{};
        int history_count = 0;
        int history_pos = 0;
        uint32_t history_accum = 0;
        uint64_t frames = 0;
        double callback_us = 0;
    } levels{};
    uint64_t capture_sample_index = 0;
    char error[512]{};
    char saved[1024]{};
    std::atomic<float> playback_speed{1.f};
    bool playback_audible = true;
    int rpm_harmonic_order = 1;
    DeviceList outputs;
    int output_device = 0;
    int output_default = 0;
    std::string output_device_preferred;
    pm::audio::listen::PcmListenSink listen;
    vr_monitor_config monitor_cfg{};

    void apply_listen()
    {
        monitor_cfg.muted = playback_audible ? 0 : 1;
        pm::audio::listen::ListenConfig lc;
        lc.mode = static_cast<pm::audio::listen::ListenMode>(monitor_cfg.mode);
        lc.follow_analysis_limits = monitor_cfg.follow_analysis_limits != 0;
        lc.low_hz = monitor_cfg.low_hz;
        lc.high_hz = monitor_cfg.high_hz;
        lc.center_hz = monitor_cfg.center_hz;
        lc.bandwidth_hz = monitor_cfg.bandwidth_hz;
        lc.gain_db = monitor_cfg.gain_db;
        lc.ab_filtered = monitor_cfg.ab_filtered != 0;
        lc.muted = monitor_cfg.muted != 0;
        lc.output_limiter = monitor_cfg.output_limiter != 0;
        lc.track_id = monitor_cfg.track_id;
        lc.repetition_hz = monitor_cfg.repetition_hz;
        listen.set_config(lc);
        if (output_device >= 0 && output_device < static_cast<int>(outputs.names.size()))
            listen.set_device_name(outputs.names[static_cast<size_t>(output_device)]);
        else if (output_default >= 0 && output_default < static_cast<int>(outputs.names.size()))
            listen.set_device_name(outputs.names[static_cast<size_t>(output_default)]);
        else
            listen.set_device_name({});
        const bool on = !lc.muted && lc.mode != pm::audio::listen::ListenMode::Off;
        listen.set_active(on);
    }

    void refresh_outputs()
    {
        std::vector<pm::audio::DeviceInfo> devs = pm::audio::enumerate_playback_devices();
        std::vector<pm::audio::DeviceInfo> filtered;
        filtered.reserve(devs.size());
        output_default = 0;
        for (auto &d : devs) {
            const auto &n = d.name;
            if (n.size() >= 8 && n.compare(n.size() - 8, 8, ".monitor") == 0)
                continue;
            filtered.push_back(std::move(d));
        }
        outputs.names.clear();
        outputs.ptrs.clear();
        int idx = 0;
        for (const auto &d : filtered) {
            outputs.names.push_back(d.name);
            if (d.is_default)
                output_default = idx;
            ++idx;
        }
        for (const auto &name : outputs.names)
            outputs.ptrs.push_back(name.c_str());
        int resolved = -1;
        if (!output_device_preferred.empty()) {
            for (size_t i = 0; i < outputs.names.size(); ++i) {
                if (outputs.names[i] == output_device_preferred) {
                    resolved = static_cast<int>(i);
                    break;
                }
            }
        }
        if (resolved >= 0) {
            output_device = resolved;
        } else if (output_device < 0 || output_device >= static_cast<int>(outputs.names.size())) {
            output_device = output_default;
        } else if (!output_device_preferred.empty()) {
            output_device = output_default;
        }
        if (!outputs.names.empty() && output_device >= 0
            && output_device < static_cast<int>(outputs.names.size()))
            output_device_preferred = outputs.names[static_cast<size_t>(output_device)];
    }

    void note(const std::string &text) {
        std::snprintf(error, sizeof error, "%s", text.c_str());
    }

    void ingest_pcm(const int16_t *pcm, size_t frames) {
        const auto t0 = std::chrono::steady_clock::now();
        if (!active.load(std::memory_order_acquire))
            return;

        const uint64_t first_sample = capture_sample_index;
        capture_sample_index += frames;

        bool want_record = false;
        {
            std::lock_guard<std::mutex> lock(io);
            want_record = recording && !playback_mode;
        }
        if (want_record)
            buffer.push(pcm, frames);

        float peak = 0, rms = 0;
        measure_levels(pcm, frames * k_channels, peak, rms);

        {
            std::lock_guard<std::mutex> lock(io);
            levels.peak = peak;
            levels.rms = rms;
            levels.frames += frames;
            levels.history_accum += static_cast<uint32_t>(frames);
            while (levels.history_accum >= k_history_interval_samples) {
                levels.history_accum -= k_history_interval_samples;
                levels.history[levels.history_pos] = peak;
                levels.history_pos = (levels.history_pos + 1) % VR_HISTORY;
                if (levels.history_count < VR_HISTORY) levels.history_count++;
            }
            const auto us = std::chrono::duration<double, std::micro>(
                                std::chrono::steady_clock::now() - t0)
                                .count();
            levels.callback_us = us;
        }

        analysis.try_push(pcm, frames, first_sample);
        listen.push_pcm(pcm, frames);
    }

    void on_pcm(const int16_t *pcm, size_t frames) { ingest_pcm(pcm, frames); }

    void finish_playback() {
        active.store(false, std::memory_order_release);
        playback_mode = false;
    }
};

void vr_session_ingest_pcm(vr_session *session, const int16_t *pcm, size_t frames)
{
    if (session)
        session->ingest_pcm(pcm, frames);
}

void vr_session_playback_finished(vr_session *session)
{
    if (!session)
        return;
    std::lock_guard<std::mutex> lock(session->io);
    session->finish_playback();
}

void vr_session_on_playback_seek(vr_session *session, uint64_t first_sample)
{
    if (!session)
        return;
    session->active.store(true, std::memory_order_release);
    session->analysis.reset_analyzer();
    {
        std::lock_guard<std::mutex> lock(session->io);
        session->playback_mode = true;
        session->capture_sample_index = first_sample;
        session->levels = {};
    }
    session->listen.reset_filters();
}

float vr_session_playback_speed(const vr_session *session)
{
    if (!session)
        return 1.f;
    const float s = session->playback_speed.load(std::memory_order_relaxed);
    return s > 0.05f ? s : 1.f;
}

extern "C" {

vr_session *vr_open(void) {
    auto *session = new vr_session();
    vr_refresh(session);
    session->refresh_outputs();
    session->monitor_cfg.mode = VR_MONITOR_BANDPASS;
    session->monitor_cfg.low_hz = 200.f;
    session->monitor_cfg.high_hz = 4000.f;
    session->monitor_cfg.center_hz = 1000.f;
    session->monitor_cfg.bandwidth_hz = 150.f;
    session->monitor_cfg.gain_db = -6.f;
    session->monitor_cfg.ab_filtered = 1;
    session->monitor_cfg.muted = 1;
    session->monitor_cfg.output_limiter = 1;
    session->apply_listen();
    session->recordings.refresh();
    session->analysis.set_enabled(true);
    return session;
}

void vr_close(vr_session *session) {
    if (!session) return;
    vr_stop(session);
    delete session;
}

void vr_refresh(vr_session *session) {
    if (!session || session->active.load()) return;
    session->mics.set(pm::audio::enumerate_capture_devices());
    session->loops.set(pm::audio::enumerate_loopback_devices());
    session->recordings.refresh();
}

int vr_device_count(vr_session *session, int loopback) {
    if (!session) return 0;
    return static_cast<int>((loopback ? session->loops : session->mics).ptrs.size());
}

const char *vr_device_name(vr_session *session, int loopback, int index) {
    if (!session) return "";
    const auto &list = loopback ? session->loops : session->mics;
    if (index < 0 || index >= static_cast<int>(list.ptrs.size())) return "";
    return list.ptrs[static_cast<size_t>(index)];
}

int vr_device_index_by_name(vr_session *session, int loopback, const char *name) {
    if (!session || !name || !name[0])
        return -1;
    const auto &list = loopback ? session->loops : session->mics;
    for (size_t i = 0; i < list.names.size(); ++i) {
        if (list.names[i] == name)
            return static_cast<int>(i);
    }
    return -1;
}

int vr_start(vr_session *session, int loopback, int device, int record) {
    if (!session) return 0;
    if (session->active.load())
        vr_stop(session);
    session->error[0] = 0;
    session->saved[0] = 0;
    const auto &list = loopback ? session->loops : session->mics;
    if (list.names.empty()) {
        session->note("no capture device");
        return 0;
    }
    if (device < 0 || device >= static_cast<int>(list.names.size())) {
        session->note("invalid device index");
        return 0;
    }
    const std::string name = list.names[static_cast<size_t>(device)];

    {
        std::lock_guard<std::mutex> lock(session->io);
        session->playback_mode = false;
        session->recording = record != 0;
        session->loopback = loopback != 0;
        session->levels = {};
        session->capture_sample_index = 0;
        if (session->recording) {
            session->buffer.clear();
            session->buffer.set_format(k_rate, k_channels);
        }
    }

    session->active.store(true, std::memory_order_release);
    session->analysis.start_worker();
    session->analysis.set_enabled(true);

    try {
        auto on_pcm = [session](const int16_t *pcm, size_t frames) { session->on_pcm(pcm, frames); };
        if (loopback) {
            std::string err;
            if (!session->desktop.start(on_pcm, name, err, k_rate, k_channels)) {
                session->active.store(false);
                std::lock_guard<std::mutex> lock(session->io);
                session->recording = false;
                session->note(err.empty() ? "loopback failed" : err);
                return 0;
            }
        } else {
            session->mic.start(on_pcm, name, k_rate, k_channels, false);
        }
    } catch (const std::exception &ex) {
        session->active.store(false);
        std::lock_guard<std::mutex> lock(session->io);
        session->recording = false;
        session->note(ex.what());
        return 0;
    }
    if (!loopback) {
        session->monitor_cfg.muted = 1;
        session->playback_audible = false;
        session->apply_listen();
    }
    return 1;
}

void vr_stop(vr_session *session) {
    if (!session) return;
    session->active.store(false, std::memory_order_release);
    session->playback.stop();
    session->mic.stop();
    session->desktop.stop();

    bool was_recording = false;
    {
        std::lock_guard<std::mutex> lock(session->io);
        was_recording = session->recording && !session->playback_mode;
        session->recording = false;
        session->playback_mode = false;
    }

    if (!was_recording) return;

    std::string path;
    try {
        path = take_path();
    } catch (...) {
        session->note("could not create recording path");
        return;
    }
    if (session->buffer.write_wav(path)) {
        std::snprintf(session->saved, sizeof session->saved, "%s", path.c_str());
        session->recordings.refresh();
    } else
        session->note("could not write the wav");
}

int vr_play_wav(vr_session *session, const char *path) {
    if (!session || !path || !path[0])
        return 0;
    vr_stop(session);
    session->error[0] = 0;
    std::string err;
    if (!session->playback.load_path(path, err)) {
        session->note(err);
        return 0;
    }
    {
        std::lock_guard<std::mutex> lock(session->io);
        session->playback_mode = true;
        session->recording = false;
        session->levels = {};
        session->capture_sample_index = 0;
    }
    session->analysis.start_worker();
    session->analysis.reset_analyzer();
    session->analysis.set_enabled(true);
    session->active.store(true, std::memory_order_release);
    session->playback.set_audible(false);
    session->apply_listen();
    if (!session->playback.start(session)) {
        session->active.store(false);
        session->note("playback failed");
        return 0;
    }
    return 1;
}

void vr_recordings_refresh(vr_session *session) {
    if (!session || session->active.load())
        return;
    session->recordings.refresh();
}

int vr_recording_count(vr_session *session) {
    if (!session)
        return 0;
    return static_cast<int>(session->recordings.ptrs.size());
}

const char *vr_recording_name(vr_session *session, int index) {
    if (!session)
        return "";
    if (index < 0 || index >= static_cast<int>(session->recordings.ptrs.size()))
        return "";
    return session->recordings.ptrs[static_cast<size_t>(index)];
}

int vr_play_recording(vr_session *session, int index) {
    if (!session || index < 0 || index >= static_cast<int>(session->recordings.paths.size()))
        return 0;
    return vr_play_wav(session, session->recordings.paths[static_cast<size_t>(index)].c_str());
}

int vr_playback_active(vr_session *session) {
    return session && session->playback_mode && session->playback.active();
}

const char *vr_playback_path(vr_session *session) {
    if (!session || !session->playback_mode)
        return "";
    return session->playback.display_name().c_str();
}

float vr_playback_progress(vr_session *session) {
    if (!session)
        return 0.f;
    if (!session->playback.loaded())
        return 0.f;
    return session->playback.progress();
}

float vr_playback_duration_sec(vr_session *session) {
    if (!session || !session->playback.loaded())
        return 0.f;
    return session->playback.duration_sec();
}

float vr_playback_position_sec(vr_session *session) {
    if (!session || !session->playback.loaded())
        return 0.f;
    return session->playback.position_sec();
}

int vr_playback_loaded(vr_session *session) {
    return session && session->playback.loaded() ? 1 : 0;
}

void vr_playback_seek(vr_session *session, float progress_01) {
    if (!session || !session->playback.loaded())
        return;
    session->active.store(true, std::memory_order_release);
    session->playback_mode = true;
    session->playback.seek_fraction(progress_01, session);
}

int vr_playback_paused(vr_session *session) {
    return session && session->playback.paused() ? 1 : 0;
}

void vr_playback_set_paused(vr_session *session, int paused) {
    if (!session)
        return;
    session->playback.set_paused(paused != 0);
}

void vr_playback_set_loop(vr_session *session, int enabled, float in_01, float out_01) {
    if (!session)
        return;
    session->playback.set_loop(enabled != 0, in_01, out_01);
}

int vr_playback_loop_enabled(vr_session *session) {
    if (!session)
        return 0;
    bool en = false;
    session->playback.loop_state(&en, nullptr, nullptr);
    return en ? 1 : 0;
}

float vr_playback_loop_in(vr_session *session) {
    if (!session)
        return 0.f;
    float v = 0.f;
    session->playback.loop_state(nullptr, &v, nullptr);
    return v;
}

float vr_playback_loop_out(vr_session *session) {
    if (!session)
        return 1.f;
    float v = 1.f;
    session->playback.loop_state(nullptr, nullptr, &v);
    return v;
}

void vr_analysis_set_harmonic_order(vr_session *session, int order) {
    if (!session)
        return;
    if (order < 1)
        order = 1;
    if (order > 24)
        order = 24;
    session->rpm_harmonic_order = order;
    session->analysis.set_harmonic_order(order);
}

int vr_analysis_harmonic_order(vr_session *session) {
    return session ? session->rpm_harmonic_order : 1;
}

namespace {
constexpr float k_playback_presets[] = {0.2f, 0.5f, 0.8f, 1.f, 1.5f, 2.f};
constexpr int k_playback_preset_count =
    static_cast<int>(sizeof k_playback_presets / sizeof k_playback_presets[0]);
constexpr int k_playback_preset_default = 3;

int playback_preset_index(const vr_session *session) {
    if (!session)
        return k_playback_preset_default;
    const float s = session->playback_speed.load(std::memory_order_relaxed);
    for (int i = 0; i < k_playback_preset_count; ++i) {
        if (std::fabs(s - k_playback_presets[i]) < 0.001f)
            return i;
    }
    return k_playback_preset_default;
}
} // namespace

int vr_playback_preset_count(void) { return k_playback_preset_count; }

float vr_playback_preset_value(int index) {
    if (index < 0 || index >= k_playback_preset_count)
        return 1.f;
    return k_playback_presets[index];
}

int vr_playback_preset(vr_session *session) { return playback_preset_index(session); }

void vr_playback_set_preset(vr_session *session, int index) {
    if (!session)
        return;
    if (index < 0)
        index = 0;
    if (index >= k_playback_preset_count)
        index = k_playback_preset_count - 1;
    session->playback_speed.store(k_playback_presets[index], std::memory_order_relaxed);
}

void vr_playback_set_audible(vr_session *session, int enabled) {
    if (!session)
        return;
    session->playback_audible = enabled != 0;
    session->playback.set_audible(false);
    session->monitor_cfg.muted = session->playback_audible ? 0 : 1;
    if (session->monitor_cfg.mode == VR_MONITOR_OFF && session->playback_audible)
        session->monitor_cfg.mode = VR_MONITOR_BANDPASS;
    session->apply_listen();
}

int vr_playback_audible(vr_session *session) {
    return session && session->playback_audible ? 1 : 0;
}

int vr_running(vr_session *session) {
    return session && session->active.load(std::memory_order_acquire);
}

int vr_recording(vr_session *session) {
    if (!session || !session->active.load()) return 0;
    std::lock_guard<std::mutex> lock(session->io);
    return session->recording ? 1 : 0;
}

void vr_read_levels(vr_session *session, vr_levels *out) {
    if (!out) return;
    std::memset(out, 0, sizeof *out);
    if (!session) return;
    std::lock_guard<std::mutex> lock(session->io);
    out->peak = session->levels.peak;
    out->rms = session->levels.rms;
    const int count = session->levels.history_count;
    out->history_count = count;
    for (int i = 0; i < count; ++i) {
        const int index = (session->levels.history_pos - count + i + VR_HISTORY) % VR_HISTORY;
        out->history[i] = session->levels.history[index];
    }
    out->frames = session->levels.frames;
    out->dropped = session->buffer.dropped_samples() + session->analysis.analyzer_dropped_frames();
    out->callback_us = session->levels.callback_us;
}

const char *vr_error(vr_session *session) {
    return session ? session->error : "";
}

const char *vr_saved_path(vr_session *session) {
    return session ? session->saved : "";
}

int vr_analysis_enable(vr_session *session, int enabled) {
    if (!session) return 0;
    session->analysis.set_enabled(enabled != 0);
    return 1;
}

int vr_analysis_read(vr_session *session, vr_analysis *out) {
    if (!session || !out) return 0;
    return session->analysis.read_analysis(out) ? 1 : 0;
}

int vr_analysis_read_spectrum(vr_session *session, int band, float *bins, uint32_t capacity,
                              uint64_t *generation, float *bin_hz, uint32_t *bin_count) {
    if (!session)
        return 0;
    return session->analysis.read_spectrum(band, bins, capacity, generation, bin_hz, bin_count)
               ? 1
               : 0;
}

int vr_analysis_read_patterns(vr_session *session, vr_pattern_snapshot *out) {
    if (!session || !out)
        return 0;
    return session->analysis.read_patterns(out) ? 1 : 0;
}

void vr_analysis_set_pattern_pinned(vr_session *session, uint64_t pattern_id, int pinned) {
    if (!session)
        return;
    session->analysis.set_pattern_pinned(pattern_id, pinned != 0);
}

void vr_analysis_set_limits(vr_session *session, const vr_analysis_limits *limits) {
    if (!session || !limits)
        return;
    session->analysis.set_limits(limits);
}

void vr_analysis_set_resolution(vr_session *session, int resolution) {
    if (!session) return;
    session->analysis.set_resolution(resolution);
}

void vr_analysis_set_reference_rpm(vr_session *session, float rpm) {
    if (!session) return;
    session->analysis.set_reference_rpm(rpm);
}

void vr_analysis_set_peak_hold(vr_session *session, int enabled) {
    if (!session) return;
    session->analysis.set_peak_hold(enabled != 0);
}

void vr_analysis_reset_peak_hold(vr_session *session) {
    if (!session) return;
    session->analysis.reset_peak_hold();
}

void vr_monitor_refresh_outputs(vr_session *session)
{
    if (!session)
        return;
    session->refresh_outputs();
    session->apply_listen();
}

int vr_output_device_count(vr_session *session)
{
    if (!session)
        return 0;
    return static_cast<int>(session->outputs.ptrs.size());
}

const char *vr_output_device_name(vr_session *session, int index)
{
    if (!session)
        return "";
    if (index < 0 || index >= static_cast<int>(session->outputs.ptrs.size()))
        return "";
    return session->outputs.ptrs[static_cast<size_t>(index)];
}

int vr_output_device_default_index(vr_session *session)
{
    if (!session)
        return 0;
    return session->output_default;
}

int vr_output_device_index_by_name(vr_session *session, const char *name)
{
    if (!session || !name || !name[0])
        return -1;
    for (size_t i = 0; i < session->outputs.names.size(); ++i) {
        if (session->outputs.names[i] == name)
            return static_cast<int>(i);
    }
    return -1;
}

void vr_monitor_set_preferred_output_name(vr_session *session, const char *name)
{
    if (!session)
        return;
    session->output_device_preferred = name ? name : "";
    session->refresh_outputs();
    session->apply_listen();
}

void vr_monitor_set_output_device(vr_session *session, int index)
{
    if (!session)
        return;
    if (index < 0 || index >= static_cast<int>(session->outputs.names.size()))
        index = session->output_default;
    session->output_device = index;
    if (index >= 0 && index < static_cast<int>(session->outputs.names.size()))
        session->output_device_preferred = session->outputs.names[static_cast<size_t>(index)];
    session->apply_listen();
}

int vr_monitor_output_device(vr_session *session)
{
    if (!session)
        return 0;
    return session->output_device;
}

void vr_monitor_set_config(vr_session *session, const vr_monitor_config *cfg)
{
    if (!session || !cfg)
        return;
    const int saved_muted = session->monitor_cfg.muted;
    vr_monitor_config merged = *cfg;
    merged.muted = saved_muted;
    const int unchanged = std::memcmp(&session->monitor_cfg, &merged, sizeof merged) == 0;
    session->monitor_cfg = merged;
    if (!unchanged)
        session->apply_listen();
    else {
        pm::audio::listen::ListenConfig lc;
        lc.mode = static_cast<pm::audio::listen::ListenMode>(session->monitor_cfg.mode);
        lc.follow_analysis_limits = session->monitor_cfg.follow_analysis_limits != 0;
        lc.low_hz = session->monitor_cfg.low_hz;
        lc.high_hz = session->monitor_cfg.high_hz;
        lc.center_hz = session->monitor_cfg.center_hz;
        lc.bandwidth_hz = session->monitor_cfg.bandwidth_hz;
        lc.gain_db = session->monitor_cfg.gain_db;
        lc.ab_filtered = session->monitor_cfg.ab_filtered != 0;
        lc.muted = session->monitor_cfg.muted != 0;
        lc.output_limiter = session->monitor_cfg.output_limiter != 0;
        lc.track_id = session->monitor_cfg.track_id;
        lc.repetition_hz = session->monitor_cfg.repetition_hz;
        session->listen.set_config(lc);
    }
}

void vr_monitor_get_config(vr_session *session, vr_monitor_config *out)
{
    if (!session || !out)
        return;
    *out = session->monitor_cfg;
}

int vr_monitor_rerouted(vr_session *session)
{
    if (!session)
        return 0;
    return session->listen.was_rerouted() ? 1 : 0;
}

} // extern "C"