#ifndef VOICE_RECORDER_SESSION_H
#define VOICE_RECORDER_SESSION_H

#include "analysis_limits.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VR_BANDS 16
#define VR_HISTORY 96
#define VR_ANALYSIS_MAX_PEAKS 32
#define VR_SPECTRUM_MAX_BINS 4097
#define VR_MAX_PATTERNS 32

typedef enum {
    VR_PATTERN_TONE = 0,
    VR_PATTERN_IMPULSE_TRAIN = 1,
    VR_PATTERN_MODULATION = 2
} vr_pattern_kind;

typedef struct {
    uint64_t id;
    int kind;
    uint64_t first_sample;
    uint64_t last_sample;
    float carrier_hz;
    float repetition_hz;
    float frequency_std_hz;
    float period_ms;
    float jitter_ms;
    float jitter_pct;
    float rms_dbfs;
    float snr_db;
    float presence_ratio;
    float confidence;
    float shaft_order;
    uint32_t event_count;
    int stable;
    int pinned;
} vr_pattern;

typedef struct {
    uint64_t generation;
    uint64_t sample_index;
    float observation_sec;
    uint32_t pattern_count;
    vr_pattern patterns[VR_MAX_PATTERNS];
} vr_pattern_snapshot;
#define VR_SOURCE_MIC 0
#define VR_SOURCE_LOOPBACK 1
#define VR_SOURCE_RECORDING 2

/* vr_analysis_enable: 0 = disabled, 1 = enabled. */
/* vr_analysis_set_resolution: 0 fast, 1 normal (default), 2 precision. */

typedef struct {
    float hz;
    float dbfs;
    float prominence_db;
} vr_spectral_peak;

typedef struct {
    uint64_t generation;
    uint64_t sample_index;

    float rms_dbfs;
    float peak_dbfs;
    float crest_factor;
    float kurtosis;

    float rpm;
    float rpm_confidence;
    float fundamental_hz;
    float reference_rpm;

    int rpm_valid;
    int warming_up;
    int clipped;

    uint64_t dropped_frames;
    uint64_t discontinuities;

    float bin_hz;
    uint32_t bin_count;

    uint32_t peak_count;
    vr_spectral_peak peaks[VR_ANALYSIS_MAX_PEAKS];
} vr_analysis;

/* One capture. The UI thread calls everything except the device callback. */
typedef struct vr_session vr_session;

typedef struct vr_levels {
    float peak;                 /* linear, 1.0 = 0 dBFS */
    float rms;
    float bands[VR_BANDS];      /* legacy; unused when analysis is enabled */
    float history[VR_HISTORY];  /* newest last */
    int history_count;
    uint64_t frames;
    uint64_t dropped;
    double callback_us;
} vr_levels;

vr_session *vr_open(void);
void vr_close(vr_session *session);
void vr_refresh(vr_session *session);

int vr_device_count(vr_session *session, int loopback);
const char *vr_device_name(vr_session *session, int loopback, int index);
/** Resolve a capture device by stored name; -1 if not present. */
int vr_device_index_by_name(vr_session *session, int loopback, const char *name);

/* record = 0 listens, record = 1 also writes a WAV on stop. 0 on failure. */
int vr_start(vr_session *session, int loopback, int device, int record);
void vr_stop(vr_session *session);
int vr_running(vr_session *session);
int vr_recording(vr_session *session);

void vr_read_levels(vr_session *session, vr_levels *out);
const char *vr_error(vr_session *session);
const char *vr_saved_path(vr_session *session);

int vr_analysis_enable(vr_session *session, int enabled);
int vr_analysis_read(vr_session *session, vr_analysis *out);
int vr_analysis_read_spectrum(vr_session *session, int band, float *bins, uint32_t capacity,
                              uint64_t *generation, float *bin_hz, uint32_t *bin_count);
int vr_analysis_read_patterns(vr_session *session, vr_pattern_snapshot *out);
void vr_analysis_set_pattern_pinned(vr_session *session, uint64_t pattern_id, int pinned);
void vr_analysis_set_limits(vr_session *session, const vr_analysis_limits *limits);
void vr_analysis_set_resolution(vr_session *session, int resolution);
void vr_analysis_set_reference_rpm(vr_session *session, float rpm);
void vr_analysis_set_harmonic_order(vr_session *session, int order);
int vr_analysis_harmonic_order(vr_session *session);
void vr_analysis_set_peak_hold(vr_session *session, int enabled);
void vr_analysis_reset_peak_hold(vr_session *session);

void vr_recordings_refresh(vr_session *session);
int vr_recording_count(vr_session *session);
const char *vr_recording_name(vr_session *session, int index);

/* Offline WAV playback at 48 kHz through the analyzer (not a second capture stack). */
int vr_play_recording(vr_session *session, int index);
int vr_play_wav(vr_session *session, const char *path);
int vr_playback_active(vr_session *session);
const char *vr_playback_path(vr_session *session);
float vr_playback_progress(vr_session *session);
float vr_playback_duration_sec(vr_session *session);
float vr_playback_position_sec(vr_session *session);
int vr_playback_loaded(vr_session *session);
void vr_playback_seek(vr_session *session, float progress_01);
int vr_playback_paused(vr_session *session);
void vr_playback_set_paused(vr_session *session, int paused);

void vr_playback_set_loop(vr_session *session, int enabled, float in_01, float out_01);
int vr_playback_loop_enabled(vr_session *session);
float vr_playback_loop_in(vr_session *session);
float vr_playback_loop_out(vr_session *session);

int vr_playback_preset_count(void);
float vr_playback_preset_value(int index);
int vr_playback_preset(vr_session *session);
void vr_playback_set_preset(vr_session *session, int index);

void vr_playback_set_audible(vr_session *session, int enabled);
int vr_playback_audible(vr_session *session);

typedef enum {
    VR_MONITOR_OFF = 0,
    VR_MONITOR_RAW,
    VR_MONITOR_BANDPASS,
    VR_MONITOR_NOTCH,
    VR_MONITOR_TRACK,
    VR_MONITOR_ENVELOPE
} vr_monitor_mode;

typedef struct {
    int mode;
    int follow_analysis_limits;
    float low_hz;
    float high_hz;
    float center_hz;
    float bandwidth_hz;
    float gain_db;
    int ab_filtered;
    int muted;
    int output_limiter;
    uint64_t track_id;
    float repetition_hz;
} vr_monitor_config;

void vr_monitor_refresh_outputs(vr_session *session);
int vr_output_device_count(vr_session *session);
const char *vr_output_device_name(vr_session *session, int index);
int vr_output_device_default_index(vr_session *session);
int vr_output_device_index_by_name(vr_session *session, const char *name);
void vr_monitor_set_preferred_output_name(vr_session *session, const char *name);
void vr_monitor_set_output_device(vr_session *session, int index);
int vr_monitor_output_device(vr_session *session);
void vr_monitor_set_config(vr_session *session, const vr_monitor_config *cfg);
void vr_monitor_get_config(vr_session *session, vr_monitor_config *out);
int vr_monitor_rerouted(vr_session *session);

#ifdef __cplusplus
}
#endif

#endif