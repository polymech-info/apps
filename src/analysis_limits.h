#ifndef VOICE_RECORDER_ANALYSIS_LIMITS_H
#define VOICE_RECORDER_ANALYSIS_LIMITS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct vr_session;

typedef enum {
    VR_THRESHOLD_ABSOLUTE = 0,
    VR_THRESHOLD_ADAPTIVE = 1,
    VR_THRESHOLD_COMBINED = 2
} vr_threshold_mode;

typedef enum {
    VR_LIMIT_PRESET_FULL = 0,
    VR_LIMIT_PRESET_MECHANICAL,
    VR_LIMIT_PRESET_WHISTLE,
    VR_LIMIT_PRESET_IMPACTS
} vr_limit_preset;

#define VR_MAX_FREQ_EXCLUSIONS 6

/** Analysis / playback nominal sample rate (Hz). */
#define VR_ANALYSIS_SAMPLE_RATE 48000u

typedef struct {
    float lo_hz;
    float hi_hz;
    int ignore_harmonics;
} vr_freq_exclusion;

typedef struct {
    int enabled;

    float freq_min_hz;
    float freq_max_hz;

    float level_min_dbfs;
    float level_max_dbfs;
    float snr_min_db;
    int use_level_max;
    int threshold_mode; /* vr_threshold_mode */

    float repeat_min_hz;
    float repeat_max_hz;
    float min_duration_sec;
    uint32_t min_cycles;

    float max_jitter_pct;
    float max_drift_hz_sec;
    float min_presence_ratio;
    int stable_only;

    uint8_t exclusion_count;
    vr_freq_exclusion exclusions[VR_MAX_FREQ_EXCLUSIONS];
} vr_analysis_limits;

typedef struct {
    float freq_min_hz;
    float freq_max_hz;
    float db_min;
    float db_max;
    int auto_scale;
    int follow_analysis_limits;
} vr_plot_range;

void vr_limits_defaults(vr_analysis_limits *l);
void vr_limits_clamp(vr_analysis_limits *l, float nyquist_hz);
void vr_limits_apply_preset(vr_analysis_limits *l, vr_limit_preset preset);

float vr_limits_nyquist_hz(void);
int vr_limits_equal(const vr_analysis_limits *a, const vr_analysis_limits *b);

void vr_limits_push(struct vr_session *session, vr_analysis_limits *limits,
                    const vr_analysis_limits *prev);

int vr_limits_add_exclusion(vr_analysis_limits *l, float center_hz, float half_width_hz,
                            int ignore_harmonics);
void vr_limits_clear_exclusions(vr_analysis_limits *l);

#ifdef __cplusplus
}
#endif

#endif