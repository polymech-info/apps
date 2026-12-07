#include "analysis_limits.h"

#include "session.h"

#include <math.h>
#include <string.h>

void vr_limits_defaults(vr_analysis_limits *l)
{
    if (!l)
        return;
    memset(l, 0, sizeof *l);
    l->enabled = 1;
    l->freq_min_hz = 200.f;
    l->freq_max_hz = 4000.f;
    l->level_min_dbfs = -65.f;
    l->level_max_dbfs = -3.f;
    l->snr_min_db = 12.f;
    l->use_level_max = 0;
    l->threshold_mode = VR_THRESHOLD_COMBINED;
    l->repeat_min_hz = 0.2f;
    l->repeat_max_hz = 200.f;
    l->min_duration_sec = 0.25f;
    l->min_cycles = 8;
    l->max_jitter_pct = 5.f;
    l->max_drift_hz_sec = 8.f;
    l->min_presence_ratio = 0.35f;
    l->stable_only = 0;
    l->exclusion_count = 0;
    memset(l->exclusions, 0, sizeof l->exclusions);
}

float vr_limits_nyquist_hz(void)
{
    return (float)VR_ANALYSIS_SAMPLE_RATE * 0.5f;
}

int vr_limits_equal(const vr_analysis_limits *a, const vr_analysis_limits *b)
{
    if (!a || !b)
        return a == b;
    if (a->enabled != b->enabled)
        return 0;
    if (a->freq_min_hz != b->freq_min_hz || a->freq_max_hz != b->freq_max_hz)
        return 0;
    if (a->level_min_dbfs != b->level_min_dbfs || a->level_max_dbfs != b->level_max_dbfs)
        return 0;
    if (a->snr_min_db != b->snr_min_db || a->use_level_max != b->use_level_max)
        return 0;
    if (a->threshold_mode != b->threshold_mode)
        return 0;
    if (a->repeat_min_hz != b->repeat_min_hz || a->repeat_max_hz != b->repeat_max_hz)
        return 0;
    if (a->min_duration_sec != b->min_duration_sec || a->min_cycles != b->min_cycles)
        return 0;
    if (a->max_jitter_pct != b->max_jitter_pct || a->max_drift_hz_sec != b->max_drift_hz_sec)
        return 0;
    if (a->min_presence_ratio != b->min_presence_ratio || a->stable_only != b->stable_only)
        return 0;
    if (a->exclusion_count != b->exclusion_count)
        return 0;
    for (uint8_t i = 0; i < a->exclusion_count; ++i) {
        const vr_freq_exclusion *ea = &a->exclusions[i];
        const vr_freq_exclusion *eb = &b->exclusions[i];
        if (ea->lo_hz != eb->lo_hz || ea->hi_hz != eb->hi_hz
            || ea->ignore_harmonics != eb->ignore_harmonics)
            return 0;
    }
    return 1;
}

void vr_limits_clamp(vr_analysis_limits *l, float nyquist_hz)
{
    if (!l)
        return;
    if (nyquist_hz < 1000.f)
        nyquist_hz = vr_limits_nyquist_hz();
    if (l->freq_min_hz < 0.f)
        l->freq_min_hz = 0.f;
    if (l->freq_max_hz > nyquist_hz)
        l->freq_max_hz = nyquist_hz;
    if (l->freq_max_hz < l->freq_min_hz + 20.f)
        l->freq_max_hz = l->freq_min_hz + 20.f;
    if (l->level_min_dbfs < -120.f)
        l->level_min_dbfs = -120.f;
    if (l->level_min_dbfs > -10.f)
        l->level_min_dbfs = -10.f;
    if (l->level_max_dbfs < l->level_min_dbfs + 6.f)
        l->level_max_dbfs = l->level_min_dbfs + 6.f;
    if (l->snr_min_db < 0.f)
        l->snr_min_db = 0.f;
    if (l->snr_min_db > 60.f)
        l->snr_min_db = 60.f;
    if (l->repeat_min_hz < 0.05f)
        l->repeat_min_hz = 0.05f;
    if (l->repeat_max_hz > 500.f)
        l->repeat_max_hz = 500.f;
    if (l->repeat_max_hz < l->repeat_min_hz + 0.1f)
        l->repeat_max_hz = l->repeat_min_hz + 0.1f;
    if (l->min_duration_sec < 0.05f)
        l->min_duration_sec = 0.05f;
    if (l->min_cycles < 1)
        l->min_cycles = 1;
    if (l->max_jitter_pct < 0.1f)
        l->max_jitter_pct = 0.1f;
    if (l->max_drift_hz_sec < 0.f)
        l->max_drift_hz_sec = 0.f;
    if (l->min_presence_ratio < 0.f)
        l->min_presence_ratio = 0.f;
    if (l->min_presence_ratio > 1.f)
        l->min_presence_ratio = 1.f;
    if (l->threshold_mode < VR_THRESHOLD_ABSOLUTE || l->threshold_mode > VR_THRESHOLD_COMBINED)
        l->threshold_mode = VR_THRESHOLD_COMBINED;
}

int vr_limits_add_exclusion(vr_analysis_limits *l, float center_hz, float half_width_hz,
                            int ignore_harmonics)
{
    if (!l || center_hz <= 0.f)
        return 0;
    if (l->exclusion_count >= VR_MAX_FREQ_EXCLUSIONS)
        return 0;
    if (half_width_hz < 2.f) {
        const float auto_w = center_hz * 0.015f;
        half_width_hz = auto_w > 4.f ? auto_w : 4.f;
    }
    vr_freq_exclusion *ex = &l->exclusions[l->exclusion_count++];
    ex->lo_hz = center_hz - half_width_hz;
    ex->hi_hz = center_hz + half_width_hz;
    if (ex->lo_hz < 0.f)
        ex->lo_hz = 0.f;
    ex->ignore_harmonics = ignore_harmonics ? 1 : 0;
    vr_limits_clamp(l, vr_limits_nyquist_hz());
    return 1;
}

void vr_limits_clear_exclusions(vr_analysis_limits *l)
{
    if (!l)
        return;
    l->exclusion_count = 0;
    memset(l->exclusions, 0, sizeof l->exclusions);
}

void vr_limits_apply_preset(vr_analysis_limits *l, vr_limit_preset preset)
{
    if (!l)
        return;
    l->enabled = 1;
    l->threshold_mode = VR_THRESHOLD_COMBINED;
    l->use_level_max = 0;
    switch (preset) {
    case VR_LIMIT_PRESET_MECHANICAL:
        l->freq_min_hz = 200.f;
        l->freq_max_hz = 10000.f;
        l->level_min_dbfs = -70.f;
        l->snr_min_db = 10.f;
        l->repeat_min_hz = 1.f;
        l->repeat_max_hz = 200.f;
        l->min_cycles = 10;
        l->max_jitter_pct = 2.f;
        l->max_drift_hz_sec = 12.f;
        break;
    case VR_LIMIT_PRESET_WHISTLE:
        l->freq_min_hz = 800.f;
        l->freq_max_hz = 5000.f;
        l->level_min_dbfs = -60.f;
        l->snr_min_db = 15.f;
        l->repeat_min_hz = 0.2f;
        l->repeat_max_hz = 10.f;
        l->min_cycles = 5;
        l->max_jitter_pct = 10.f;
        l->max_drift_hz_sec = 4.f;
        break;
    case VR_LIMIT_PRESET_IMPACTS:
        l->freq_min_hz = 200.f;
        l->freq_max_hz = 10000.f;
        l->level_min_dbfs = -68.f;
        l->snr_min_db = 10.f;
        l->repeat_min_hz = 1.f;
        l->repeat_max_hz = 200.f;
        l->min_cycles = 10;
        l->max_jitter_pct = 2.f;
        l->max_drift_hz_sec = 20.f;
        break;
    default:
        l->freq_min_hz = 20.f;
        l->freq_max_hz = 20000.f;
        l->level_min_dbfs = -80.f;
        l->snr_min_db = 8.f;
        l->repeat_min_hz = 0.2f;
        l->repeat_max_hz = 200.f;
        l->min_cycles = 8;
        l->max_jitter_pct = 8.f;
        l->max_drift_hz_sec = 15.f;
        break;
    }
    vr_limits_clamp(l, vr_limits_nyquist_hz());
}

void vr_limits_push(vr_session *session, vr_analysis_limits *limits, const vr_analysis_limits *prev)
{
    if (!limits)
        return;
    vr_limits_clamp(limits, vr_limits_nyquist_hz());
    if (!session)
        return;
    if (!prev || !vr_limits_equal(limits, prev))
        vr_analysis_set_limits(session, limits);
}