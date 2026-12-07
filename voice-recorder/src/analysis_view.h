#ifndef VOICE_RECORDER_ANALYSIS_VIEW_H
#define VOICE_RECORDER_ANALYSIS_VIEW_H

#include "analysis_limits.h"
#include "i18n.h"
#include "session.h"

#include <cui/cui.h>
#include <stdint.h>

typedef enum {
    VR_VIEW_WAVEFORM = 0,
    VR_VIEW_SPECTRUM,
    VR_VIEW_WATERFALL,
    VR_VIEW_RPM,
    VR_VIEW_TRACKING
} vr_view;

typedef struct {
    float freq_max;
    float freq_min;
    float freq_mean;
    float freq_avg;
    float peak_max;
    float peak_min;
    float peak_mean;
    float peak_avg;
    int primed;
} vr_info_stats;

typedef struct {
    float freq_min;
    float freq_max;
    float db_min;
    float db_max;
    float cursor_hz;
    int harmonic_order;
    int pinned_cursor;
    float wave_scale;
    float spectrum_smooth; /* 0 = raw spectrum, 1 = heavy temporal smoothing */
    int follow_analysis_limits;
} vr_plot_state;

typedef struct {
    vr_view view;
    vr_plot_state plot;
    vr_analysis analysis;
    float spectrum[VR_SPECTRUM_MAX_BINS];
    float spectrum_hold[VR_SPECTRUM_MAX_BINS];
    float spectrum_vis[VR_SPECTRUM_MAX_BINS];
    int spectrum_vis_ready;
    int spectrum_acquired;
    int spectrum_was_warming;
    int peak_hold_ready;
    float spectrum_display_bin_hz;
    uint32_t spectrum_display_bin_count;
    int display_band;
    int spectrum_snap_band;
    float rpm_history[256];
    int rpm_history_count;
    int rpm_history_pos;
    float wf_rows[96][512];
    int wf_row;
    int wf_rows_pushed;
    float wf_freq_min;
    float wf_freq_max;
    float wf_db_min;
    float wf_db_max;
    uint64_t spectrum_generation;
    int peak_hold;
    int frozen;
    int limits_panel_open;
    int limits_advanced_open;
    int limits_drag;
    float spec_context_hz;
    vr_analysis_limits limits;
    vr_analysis_limits limits_applied;
    int loop_enabled;
    float loop_in;
    float loop_out;
    int loop_dirty;
    int loop_synced;
    int tl_drag;
    int tl_drag_prev;
    float tl_loop_move_anchor;
    float tl_last_seek_frac;
    float tl_drag_loop_in;
    float tl_drag_loop_out;
    int tl_drag_saved;
    cui_id timeline_widget_id;
    vr_levels freeze_levels;
    vr_pattern_snapshot patterns;
    uint64_t selected_pattern_id;
    vr_info_stats info_stats;
    uint64_t info_stats_generation;
} vr_analysis_ui;

void vr_analysis_ui_reset(vr_analysis_ui *ui);
void vr_analysis_ui_sync(vr_analysis_ui *ui, vr_session *session, int analyzer_active);
void vr_analysis_ui_input(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session,
                          const vr_levels *levels, int library_mode);
void vr_analysis_context_draw(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session,
                              const vr_copy *copy, const vr_levels *levels);
void vr_limits_sync_plot(vr_analysis_ui *ui);
void vr_monitor_sync_from_analysis(vr_analysis_ui *ui, vr_session *session);
void vr_analysis_plot_draw(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session,
                           const vr_copy *copy, const vr_levels *levels, int analyzer_active);
void vr_transport_draw(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session, const vr_copy *copy,
                       const vr_levels *levels, int library_mode);

#endif