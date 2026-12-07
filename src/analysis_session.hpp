#pragma once

#include "analysis_limits.h"
#include "session.h"

#include <atomic>
#include <cstdint>
#include <thread>

struct VrPcmQueue;
struct VrAnalysisState;

struct AnalysisSession {
    AnalysisSession();
    ~AnalysisSession();

    AnalysisSession(const AnalysisSession&) = delete;
    AnalysisSession& operator=(const AnalysisSession&) = delete;

    void start_worker();
    void stop_worker();

    void set_enabled(bool enabled);
    bool enabled() const noexcept;

    void try_push(const std::int16_t* pcm, std::size_t frames, std::uint64_t first_sample);

    void set_resolution(int resolution);
    void set_reference_rpm(float rpm);
    void set_harmonic_order(int order);
    void set_peak_hold(bool enabled);
    void reset_peak_hold();
    void reset_analyzer();

    bool read_analysis(vr_analysis* out) const;
    bool read_spectrum(int band, float* bins, std::uint32_t capacity, std::uint64_t* generation,
                       float* bin_hz, std::uint32_t* bin_count) const;

    bool read_patterns(vr_pattern_snapshot* out) const;
    void set_pattern_pinned(std::uint64_t id, bool pinned);
    void set_limits(const vr_analysis_limits* limits);

    std::uint64_t analyzer_dropped_frames() const noexcept;

private:
    void worker_main();

    VrPcmQueue* queue_ = nullptr;
    VrAnalysisState* holder_ = nullptr;

    std::thread worker_;
    std::atomic<bool> worker_run_{false};
    std::atomic<bool> enabled_{false};
    std::atomic<std::uint64_t> dropped_{0};
    mutable std::atomic<std::uint64_t> last_generation_{0};
};