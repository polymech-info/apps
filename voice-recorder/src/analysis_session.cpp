#include "analysis_session.hpp"

#include "pm/audio/analysis/analyzer.hpp"
#include "pm/audio/analysis/limits.hpp"
#include "pm/audio/analysis/pattern_tracker.hpp"

#include "analysis_limits.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

constexpr std::size_t k_max_queued_samples = 96000;

struct PcmChunk {
    std::uint64_t first_sample = 0;
    std::vector<std::int16_t> pcm;
};

struct VrPcmQueue {
    std::mutex mu;
    std::deque<PcmChunk> chunks;
    std::size_t samples = 0;
};

struct VrAnalysisState {
public:
    pm::audio::analysis::Analyzer analyzer{
        pm::audio::analysis::Config{.sample_rate = 48000, .channels = 1}};
    pm::audio::analysis::PatternTracker pattern_tracker;
    vr_analysis_limits limits{};
    std::uint64_t limits_token = 0;
    float reference_rpm = 0.f;
    int harmonic_order = 1;
    mutable std::mutex snap_mu;
    mutable std::mutex pattern_mu;
    pm::audio::analysis::Snapshot latest{};
    pm::audio::analysis::PatternSnapshot patterns{};

    void publish(const pm::audio::analysis::Snapshot& snap)
    {
        std::lock_guard lock(snap_mu);
        latest = snap;
    }

    bool copy_snapshot(pm::audio::analysis::Snapshot& out) const
    {
        std::lock_guard lock(snap_mu);
        if (latest.generation == 0)
            return false;
        out = latest;
        return true;
    }
};

static pm::audio::analysis::SpectrumBand vr_band(int band)
{
    return band == 0 ? pm::audio::analysis::SpectrumBand::LowFrequency
                     : pm::audio::analysis::SpectrumBand::FullBandwidth;
}

static void fill_vr_analysis(const pm::audio::analysis::Snapshot& snap, vr_analysis& out,
                             float reference_rpm, int harmonic_order)
{
    std::memset(&out, 0, sizeof out);
    out.generation = snap.generation;
    out.sample_index = snap.sample_index;
    out.rms_dbfs = snap.metrics.rms_dbfs;
    out.peak_dbfs = snap.metrics.peak_dbfs;
    out.crest_factor = snap.metrics.crest_factor;
    out.kurtosis = snap.metrics.kurtosis;
    out.dropped_frames = snap.metrics.dropped_frames;
    out.discontinuities = snap.metrics.discontinuities;
    out.warming_up = snap.metrics.warming_up ? 1 : 0;
    out.clipped = snap.metrics.clipped ? 1 : 0;
    out.reference_rpm = reference_rpm;
    if (snap.metrics.rpm.valid) {
        out.rpm_valid = 1;
        out.rpm = snap.metrics.rpm.rpm;
        out.fundamental_hz = snap.metrics.rpm.fundamental_hz;
        out.rpm_confidence = snap.metrics.rpm.confidence;
        if (harmonic_order > 1) {
            const float div = static_cast<float>(harmonic_order);
            out.rpm /= div;
            out.fundamental_hz /= div;
        }
    }
    const bool warming = snap.metrics.warming_up;
    const auto band = warming ? pm::audio::analysis::SpectrumBand::FullBandwidth
                              : pm::audio::analysis::SpectrumBand::LowFrequency;
    const auto& b = snap.bands[static_cast<std::size_t>(band)];
    out.bin_hz = b.bin_hz;
    out.bin_count = b.bin_count;
    out.peak_count = std::min(snap.peak_count, static_cast<std::uint32_t>(VR_ANALYSIS_MAX_PEAKS));
    for (std::uint32_t i = 0; i < out.peak_count; ++i) {
        out.peaks[i].hz = snap.peaks[i].hz;
        out.peaks[i].dbfs = snap.peaks[i].dbfs;
        out.peaks[i].prominence_db = snap.peaks[i].prominence_db;
    }
}

static pm::audio::analysis::AnalysisLimits to_cpp_limits(const vr_analysis_limits& in)
{
    pm::audio::analysis::AnalysisLimits out;
    out.enabled = in.enabled != 0;
    out.freq_min_hz = in.freq_min_hz;
    out.freq_max_hz = in.freq_max_hz;
    out.level_min_dbfs = in.level_min_dbfs;
    out.level_max_dbfs = in.level_max_dbfs;
    out.snr_min_db = in.snr_min_db;
    out.use_level_max = in.use_level_max != 0;
    out.threshold_mode =
        static_cast<pm::audio::analysis::ThresholdMode>(in.threshold_mode);
    out.repeat_min_hz = in.repeat_min_hz;
    out.repeat_max_hz = in.repeat_max_hz;
    out.min_duration_sec = in.min_duration_sec;
    out.min_cycles = in.min_cycles;
    out.max_jitter_pct = in.max_jitter_pct;
    out.max_drift_hz_sec = in.max_drift_hz_sec;
    out.min_presence_ratio = in.min_presence_ratio;
    out.stable_only = in.stable_only != 0;
    out.exclusion_count = in.exclusion_count;
    if (out.exclusion_count > pm::audio::analysis::k_max_freq_exclusions)
        out.exclusion_count = pm::audio::analysis::k_max_freq_exclusions;
    for (std::uint8_t i = 0; i < out.exclusion_count; ++i) {
        out.exclusions[i].lo_hz = in.exclusions[i].lo_hz;
        out.exclusions[i].hi_hz = in.exclusions[i].hi_hz;
        out.exclusions[i].ignore_harmonics = in.exclusions[i].ignore_harmonics != 0;
    }
    return out;
}

AnalysisSession::AnalysisSession()
    : queue_(new VrPcmQueue()),
      holder_(new VrAnalysisState())
{
    vr_limits_defaults(&holder_->limits);
    holder_->pattern_tracker.set_limits(to_cpp_limits(holder_->limits));
}

AnalysisSession::~AnalysisSession()
{
    stop_worker();
    delete holder_;
    delete queue_;
}

void AnalysisSession::start_worker()
{
    if (worker_run_.load())
        return;
    worker_run_.store(true);
    worker_ = std::thread([this] { worker_main(); });
}

void AnalysisSession::stop_worker()
{
    worker_run_.store(false);
    if (worker_.joinable())
        worker_.join();
    {
        std::lock_guard lock(queue_->mu);
        queue_->chunks.clear();
        queue_->samples = 0;
    }
}

void AnalysisSession::set_enabled(bool enabled)
{
    enabled_.store(enabled);
    if (enabled)
        start_worker();
}

bool AnalysisSession::enabled() const noexcept
{
    return enabled_.load();
}

void AnalysisSession::try_push(const std::int16_t* pcm, std::size_t frames, std::uint64_t first_sample)
{
    if (!enabled_.load(std::memory_order_relaxed) || !pcm || frames == 0)
        return;
    if (!queue_->mu.try_lock()) {
        dropped_.fetch_add(frames, std::memory_order_relaxed);
        return;
    }
  const bool ok = (queue_->samples + frames) <= k_max_queued_samples;
    if (ok) {
        PcmChunk chunk;
        chunk.first_sample = first_sample;
        chunk.pcm.assign(pcm, pcm + frames);
        queue_->chunks.push_back(std::move(chunk));
        queue_->samples += frames;
    }
    queue_->mu.unlock();
    if (!ok)
        dropped_.fetch_add(frames, std::memory_order_relaxed);
}

void AnalysisSession::set_resolution(int resolution)
{
    pm::audio::analysis::Resolution r = pm::audio::analysis::Resolution::Normal;
    if (resolution == 0)
        r = pm::audio::analysis::Resolution::Fast;
    else if (resolution == 2)
        r = pm::audio::analysis::Resolution::Precision;
    holder_->analyzer.set_resolution(r);
}

void AnalysisSession::set_reference_rpm(float rpm)
{
    holder_->reference_rpm = rpm;
    holder_->analyzer.set_reference_rpm(rpm);
}

void AnalysisSession::set_harmonic_order(int order)
{
    if (order < 1)
        order = 1;
    if (order > 24)
        order = 24;
    holder_->harmonic_order = order;
    holder_->analyzer.set_preferred_harmonic_order(order);
}

void AnalysisSession::set_peak_hold(bool enabled)
{
    holder_->analyzer.set_peak_hold(enabled);
}

void AnalysisSession::reset_peak_hold()
{
    holder_->analyzer.reset_peak_hold();
}

void AnalysisSession::reset_analyzer()
{
    holder_->analyzer.reset();
    holder_->pattern_tracker.reset();
    {
        std::lock_guard lock(holder_->pattern_mu);
        holder_->patterns = {};
    }
    dropped_.store(0, std::memory_order_relaxed);
}

static void fill_vr_pattern_snapshot(const pm::audio::analysis::PatternSnapshot& src,
                                   vr_pattern_snapshot* out)
{
    if (!out)
        return;
    std::memset(out, 0, sizeof *out);
    out->generation = src.generation;
    out->sample_index = src.sample_index;
    out->observation_sec = src.observation_sec;
    out->pattern_count = src.count;
    const std::uint32_t n =
        src.count < VR_MAX_PATTERNS ? src.count : static_cast<std::uint32_t>(VR_MAX_PATTERNS);
    for (std::uint32_t i = 0; i < n; ++i) {
        const auto& p = src.patterns[i];
        vr_pattern* d = &out->patterns[i];
        d->id = p.id;
        d->kind = static_cast<int>(p.kind);
        d->first_sample = p.first_sample;
        d->last_sample = p.last_sample;
        d->carrier_hz = p.carrier_hz;
        d->repetition_hz = p.repetition_hz;
        d->frequency_std_hz = p.frequency_std_hz;
        d->period_ms = p.period_ms;
        d->jitter_ms = p.jitter_ms;
        d->jitter_pct = p.jitter_pct;
        d->rms_dbfs = p.rms_dbfs;
        d->snr_db = p.snr_db;
        d->presence_ratio = p.presence_ratio;
        d->confidence = p.confidence;
        d->shaft_order = p.shaft_order;
        d->event_count = p.event_count;
        d->stable = p.stable ? 1 : 0;
        d->pinned = p.pinned ? 1 : 0;
    }
}

bool AnalysisSession::read_patterns(vr_pattern_snapshot* out) const
{
    if (!out)
        return false;
    pm::audio::analysis::PatternSnapshot snap;
    {
        std::lock_guard lock(holder_->pattern_mu);
        snap = holder_->patterns;
    }
    if (snap.generation == 0)
        return false;
    fill_vr_pattern_snapshot(snap, out);
    return true;
}

void AnalysisSession::set_pattern_pinned(std::uint64_t id, bool pinned)
{
    holder_->pattern_tracker.set_pinned(id, pinned);
    std::lock_guard lock(holder_->pattern_mu);
    holder_->patterns = holder_->pattern_tracker.snapshot();
}

void AnalysisSession::set_limits(const vr_analysis_limits* limits)
{
    if (!limits)
        return;
    const bool changed = std::memcmp(&holder_->limits, limits, sizeof *limits) != 0;
    holder_->limits = *limits;
    if (!changed)
        return;
    ++holder_->limits_token;
    holder_->pattern_tracker.set_limits(to_cpp_limits(holder_->limits));
    holder_->pattern_tracker.reset();
    std::lock_guard lock(holder_->pattern_mu);
    holder_->patterns = {};
}

bool AnalysisSession::read_analysis(vr_analysis* out) const
{
    if (!out)
        return false;
    pm::audio::analysis::Snapshot snap;
    if (!holder_->copy_snapshot(snap))
        return false;
    fill_vr_analysis(snap, *out, holder_->reference_rpm, holder_->harmonic_order);
    out->dropped_frames += dropped_.load(std::memory_order_relaxed);
    return true;
}

bool AnalysisSession::read_spectrum(int band, float* bins, std::uint32_t capacity,
                                    std::uint64_t* generation, float* bin_hz,
                                    std::uint32_t* bin_count) const
{
    if (!bins || capacity == 0)
        return false;
    pm::audio::analysis::Snapshot snap;
    if (!holder_->copy_snapshot(snap))
        return false;
    const auto& b = snap.bands[static_cast<std::size_t>(vr_band(band))];
    const std::uint32_t n = std::min(capacity, b.bin_count);
    for (std::uint32_t i = 0; i < n; ++i)
        bins[i] = b.amplitude_dbfs[i];
    if (generation)
        *generation = snap.generation;
    if (bin_hz)
        *bin_hz = b.bin_hz;
    if (bin_count)
        *bin_count = b.bin_count;
    return n > 0;
}

std::uint64_t AnalysisSession::analyzer_dropped_frames() const noexcept
{
    return dropped_.load(std::memory_order_relaxed);
}

void AnalysisSession::worker_main()
{
    while (worker_run_.load(std::memory_order_relaxed)) {
        PcmChunk chunk;
        {
            std::lock_guard lock(queue_->mu);
            if (queue_->chunks.empty()) {
                /* release lock before sleep */
            } else {
                chunk = std::move(queue_->chunks.front());
                queue_->samples -= chunk.pcm.size();
                queue_->chunks.pop_front();
            }
        }
        if (chunk.pcm.empty()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }
        holder_->pattern_tracker.process_pcm(chunk.pcm.data(), chunk.pcm.size(), chunk.first_sample);
        holder_->analyzer.process(chunk.pcm.data(), chunk.pcm.size(), chunk.first_sample);
        pm::audio::analysis::Snapshot snap;
        if (holder_->analyzer.read_snapshot(snap)) {
            snap.metrics.dropped_frames = dropped_.load(std::memory_order_relaxed);
            const auto& full = snap.bands[static_cast<std::size_t>(
                pm::audio::analysis::SpectrumBand::FullBandwidth)];
            holder_->pattern_tracker.process_spectrum(full.amplitude_dbfs.data(), full.bin_count,
                                                      full.bin_hz, snap.sample_index);
            if (snap.metrics.rpm.valid)
                holder_->pattern_tracker.set_shaft_hz(snap.metrics.rpm.fundamental_hz);
            {
                std::lock_guard lock(holder_->pattern_mu);
                holder_->patterns = holder_->pattern_tracker.snapshot();
            }
            holder_->publish(snap);
            last_generation_.store(snap.generation, std::memory_order_relaxed);
        }
    }
}