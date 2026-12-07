#include "analysis_view.h"

#include "analysis_limits.h"

#include <cui/cui_icons.h>

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(VR_SPECTRUM_MAX_BINS >= 4096 / 2 + 1, "Insufficient spectrum buffer capacity");
#endif

enum {
    k_spec_fft_size = 4096,
    k_spec_display_bins = k_spec_fft_size / 2 + 1,
};

static const float k_spec_full_bin_hz = 48000.0f / (float)k_spec_fft_size;
static const float k_db_silence = -120.f;
static const float k_loop_min_ms = 50.f;

static const vr_pattern *pattern_by_id(const vr_pattern_snapshot *snap, uint64_t id);

typedef struct {
    float freq_max;
    float freq_min;
    float freq_mean;
    float db_max;
    float db_min;
    float db_mean;
    int count;
} vr_frame_peak_stats;

static void info_stats_reset(vr_info_stats *s)
{
    memset(s, 0, sizeof *s);
}

static void frame_peak_stats_from_spectrum(const vr_analysis_ui *ui, const float *spec,
                                           uint32_t bin_count, float bin_hz, vr_frame_peak_stats *out)
{
    const float f0 = ui->plot.freq_min;
    const float f1 = ui->plot.freq_max;
    if (!spec || bin_count < 4 || bin_hz <= 0.f)
        return;

    uint32_t b0 = (uint32_t)(f0 / bin_hz);
    uint32_t b1 = (uint32_t)(f1 / bin_hz) + 1u;
    if (b0 >= bin_count)
        return;
    if (b1 > bin_count)
        b1 = bin_count;
    if (b1 <= b0 + 1u)
        return;

    uint32_t best = b0;
    float best_db = spec[b0];
    for (uint32_t b = b0 + 1u; b < b1; ++b) {
        if (spec[b] > best_db) {
            best_db = spec[b];
            best = b;
        }
    }
    const float hz = (float)best * bin_hz;
    out->freq_max = out->freq_min = out->freq_mean = hz;
    out->db_max = out->db_min = out->db_mean = best_db;
    out->count = 1;
}

static void frame_peak_stats(const vr_analysis_ui *ui, const float *spec, uint32_t bin_count,
                             float bin_hz, vr_frame_peak_stats *out)
{
    memset(out, 0, sizeof *out);
    const float f0 = ui->plot.freq_min;
    const float f1 = ui->plot.freq_max;
    const vr_analysis *a = &ui->analysis;
    float fsum = 0.f;
    float dsum = 0.f;
    int n = 0;

    for (uint32_t i = 0; i < a->peak_count; ++i) {
        const float hz = a->peaks[i].hz;
        if (hz < f0 || hz > f1)
            continue;
        const float db = a->peaks[i].dbfs;
        if (n == 0) {
            out->freq_max = out->freq_min = hz;
            out->db_max = out->db_min = db;
        } else {
            if (hz > out->freq_max)
                out->freq_max = hz;
            if (hz < out->freq_min)
                out->freq_min = hz;
            if (db > out->db_max)
                out->db_max = db;
            if (db < out->db_min)
                out->db_min = db;
        }
        fsum += hz;
        dsum += db;
        ++n;
    }

    if (n == 0)
        frame_peak_stats_from_spectrum(ui, spec, bin_count, bin_hz, out);
    else {
        out->count = n;
        out->freq_mean = fsum / (float)n;
        out->db_mean = dsum / (float)n;
    }
}

static void info_stats_push(vr_info_stats *s, const vr_frame_peak_stats *f)
{
    if (f->count <= 0)
        return;
    if (!s->primed) {
        s->freq_max = f->freq_max;
        s->freq_min = f->freq_min;
        s->freq_mean = f->freq_mean;
        s->freq_avg = f->freq_mean;
        s->peak_max = f->db_max;
        s->peak_min = f->db_min;
        s->peak_mean = f->db_mean;
        s->peak_avg = f->db_mean;
        s->primed = 1;
        return;
    }
    if (f->freq_max > s->freq_max)
        s->freq_max = f->freq_max;
    if (f->freq_min < s->freq_min)
        s->freq_min = f->freq_min;
    if (f->db_max > s->peak_max)
        s->peak_max = f->db_max;
    if (f->db_min < s->peak_min)
        s->peak_min = f->db_min;
    s->freq_mean = f->freq_mean;
    s->peak_mean = f->db_mean;
    s->freq_avg = 0.9f * s->freq_avg + 0.1f * f->freq_mean;
    s->peak_avg = 0.9f * s->peak_avg + 0.1f * f->db_mean;
}

static void info_kv_line(cui_ctx *ctx, const char *label, const char *value, cui_color dim,
                         float width_px)
{
    cui_column(ctx, .width = width_px > 0.f ? CUI_PX(width_px) : CUI_FILL, .gap = 1) {
        cui_text(ctx, label, .size = 9.f, .color = dim, .width = CUI_FILL);
        cui_text(ctx, value, .font = CUI_FONT_MONO, .size = 10.f, .width = CUI_FILL);
    }
}

static void info_peak_group(cui_ctx *ctx, const char *title, const char *unit, int ready,
                            const vr_info_stats *stats, float max_v, float mean_v, float min_v,
                            float avg_v, int freq)
{
    const cui_color dim = CUI_COLOR_TEXT_SECONDARY;
    char hdr[40];
    char val[5][20];
    const char *dash = "—";

    snprintf(hdr, sizeof hdr, "%s · %s", title, unit);
    cui_text(ctx, hdr, .font = CUI_FONT_MEDIUM, .size = 10.f, .color = dim);

    if (ready && stats->primed) {
        if (freq) {
            snprintf(val[0], sizeof val[0], "%.0f", max_v);
            snprintf(val[1], sizeof val[1], "%.0f", mean_v);
            snprintf(val[2], sizeof val[2], "%.0f", min_v);
            snprintf(val[3], sizeof val[3], "%.0f", avg_v);
        } else {
            snprintf(val[0], sizeof val[0], "%.1f", max_v);
            snprintf(val[1], sizeof val[1], "%.1f", mean_v);
            snprintf(val[2], sizeof val[2], "%.1f", min_v);
            snprintf(val[3], sizeof val[3], "%.1f", avg_v);
        }
    } else {
        val[0][0] = val[1][0] = val[2][0] = val[3][0] = '\0';
    }

    cui_column(ctx, .width = CUI_FILL, .gap = 6) {
        cui_row(ctx, .width = CUI_FILL, .gap = 6) {
            info_kv_line(ctx, "Max", ready && stats->primed ? val[0] : dash, dim, 50.f);
            info_kv_line(ctx, "Mean", ready && stats->primed ? val[1] : dash, dim, 50.f);
        }
        cui_row(ctx, .width = CUI_FILL, .gap = 6) {
            info_kv_line(ctx, "Min", ready && stats->primed ? val[2] : dash, dim, 50.f);
            info_kv_line(ctx, "Avg", ready && stats->primed ? val[3] : dash, dim, 50.f);
        }
    }
}

static void vr_info_metrics_block(cui_ctx *ctx, const vr_analysis_ui *ui, const vr_levels *levels,
                                  const vr_copy *copy)
{
    const cui_color dim = CUI_COLOR_TEXT_SECONDARY;
    const float peak_db = levels->peak > 0.00001f ? 20.f * log10f(levels->peak) : -100.f;
    const float rms_db = levels->rms > 0.00001f ? 20.f * log10f(levels->rms) : -100.f;
    char buf[28];

    cui_separator(ctx);
    cui_text(ctx, "Signal", .font = CUI_FONT_MEDIUM, .size = 10.f, .color = dim);
    cui_column(ctx, .width = CUI_FILL, .gap = 6) {
        if (ui->analysis.rpm_valid)
            snprintf(buf, sizeof buf, "%.0f", ui->analysis.rpm);
        else
            snprintf(buf, sizeof buf, "—");
        info_kv_line(ctx, copy->estimated_rpm, buf, dim, 0.f);

        if (ui->analysis.fundamental_hz > 0.f)
            snprintf(buf, sizeof buf, "%.1f Hz", ui->analysis.fundamental_hz);
        else
            snprintf(buf, sizeof buf, "—");
        info_kv_line(ctx, copy->fundamental, buf, dim, 0.f);

        snprintf(buf, sizeof buf, "%.1f", peak_db);
        info_kv_line(ctx, copy->peak, buf, dim, 0.f);

        snprintf(buf, sizeof buf, "%.1f", rms_db);
        info_kv_line(ctx, "RMS", buf, dim, 0.f);

        snprintf(buf, sizeof buf, "%.2f", ui->analysis.crest_factor);
        info_kv_line(ctx, "Crest", buf, dim, 0.f);

        snprintf(buf, sizeof buf, "%llu",
                 (unsigned long long)(ui->analysis.dropped_frames + levels->dropped));
        info_kv_line(ctx, copy->audio_drops, buf, dim, 0.f);

        if (ui->analysis.rpm_valid) {
            snprintf(buf, sizeof buf, "%.0f%%", ui->analysis.rpm_confidence * 100.f);
            info_kv_line(ctx, copy->confidence, buf, dim, 0.f);
        }
    }
}

static void vr_info_rail_draw(cui_ctx *ctx, vr_analysis_ui *ui, const vr_levels *levels,
                              const vr_copy *copy, int info_ready, int show_signal)
{
    cui_column(ctx, .width = CUI_PX(118), .min_width = 108, .max_width = 132, .height = CUI_FILL,
               .gap = 0) {
        cui_card(ctx, .width = CUI_FILL, .height = CUI_FILL, .pad = 8, .gap = 6) {
            cui_text(ctx, "Info", .font = CUI_FONT_MEDIUM, .size = 11.f);
            cui_scroll(ctx, .id = "info_rail", .width = CUI_FILL, .height = CUI_FILL) {
                cui_column(ctx, .width = CUI_FILL, .gap = 10) {
                    info_peak_group(ctx, "Frequency", "Hz", info_ready, &ui->info_stats,
                                    ui->info_stats.freq_max, ui->info_stats.freq_mean,
                                    ui->info_stats.freq_min, ui->info_stats.freq_avg, 1);
                    info_peak_group(ctx, "Peak", "dBFS", info_ready, &ui->info_stats,
                                    ui->info_stats.peak_max, ui->info_stats.peak_mean,
                                    ui->info_stats.peak_min, ui->info_stats.peak_avg, 0);
                    if (show_signal)
                        vr_info_metrics_block(ctx, ui, levels, copy);
                }
            }
        }
    }
}

enum {
    k_tl_drag_none = 0,
    k_tl_drag_seek,
    k_tl_drag_loop_in,
    k_tl_drag_loop_out,
    k_tl_drag_loop_move,
};

static float tl_clamp01(float t)
{
    if (t < 0.f)
        return 0.f;
    if (t > 1.f)
        return 1.f;
    return t;
}

static cui_rect tl_track_rect(cui_rect canvas)
{
    const float pad = 3.f;
    return (cui_rect){canvas.x + pad, canvas.y + pad + 4.f, canvas.w - pad * 2.f,
                      canvas.h - pad * 2.f - 8.f};
}

static float tl_frac_from_x(cui_rect track, float x)
{
    if (track.w < 1.f)
        return 0.f;
    return tl_clamp01((x - track.x) / track.w);
}

static float loop_min_span_frac(float duration_sec)
{
    if (duration_sec <= 0.01f)
        return 0.001f;
    float span = (k_loop_min_ms * 0.001f) / duration_sec;
    if (span < 0.0001f)
        span = 0.0001f;
    if (span > 0.25f)
        span = 0.25f;
    return span;
}

static void vr_loop_normalize(vr_analysis_ui *ui, float duration_sec)
{
    const float span = loop_min_span_frac(duration_sec);
    ui->loop_in = tl_clamp01(ui->loop_in);
    ui->loop_out = tl_clamp01(ui->loop_out);
    if (ui->loop_out < ui->loop_in + span) {
        if (ui->loop_out > 1.f - span * 0.5f) {
            ui->loop_out = 1.f;
            ui->loop_in = tl_clamp01(1.f - span);
        } else {
            ui->loop_out = ui->loop_in + span;
            if (ui->loop_out > 1.f) {
                ui->loop_out = 1.f;
                ui->loop_in = tl_clamp01(1.f - span);
            }
        }
    }
    if (ui->loop_in < 0.f)
        ui->loop_in = 0.f;
    if (ui->loop_out > 1.f)
        ui->loop_out = 1.f;
}

static void vr_loop_mark_dirty(vr_analysis_ui *ui)
{
    ui->loop_dirty = 1;
}

static void vr_loop_commit(vr_session *session, vr_analysis_ui *ui)
{
    if (!ui->loop_dirty)
        return;
    vr_playback_set_loop(session, ui->loop_enabled, ui->loop_in, ui->loop_out);
    ui->loop_dirty = 0;
}

static int tl_pick_drag(cui_ctx *ctx, float mx, float loop_in, float loop_out, int loop_on,
                        float min_span_frac, cui_rect track, float *move_anchor_out)
{
    const float hit = 14.f;
    const int alt = (cui_key_mods(ctx) & CUI_MOD_ALT) != 0;
    if (loop_on && loop_out > loop_in + min_span_frac) {
        const float x0 = track.x + track.w * loop_in;
        const float x1 = track.x + track.w * loop_out;
        const float d0 = fabsf(mx - x0);
        const float d1 = fabsf(mx - x1);
        if (d0 <= hit && d1 <= hit)
            return d0 <= d1 ? k_tl_drag_loop_in : k_tl_drag_loop_out;
        if (d0 <= hit)
            return k_tl_drag_loop_in;
        if (d1 <= hit)
            return k_tl_drag_loop_out;
        if (alt && mx > x0 && mx < x1) {
            if (move_anchor_out)
                *move_anchor_out = tl_frac_from_x(track, mx) - loop_in;
            return k_tl_drag_loop_move;
        }
    }
    return k_tl_drag_seek;
}

static void vr_seek_delta_sec(vr_session *session, float delta_sec)
{
    const float dur = vr_playback_duration_sec(session);
    if (dur <= 0.f)
        return;
    const float p = vr_playback_progress(session) + delta_sec / dur;
    vr_playback_seek(session, tl_clamp01(p));
}

static void vr_seek_step_fraction(vr_session *session, float step)
{
    const float p = vr_playback_progress(session) + step;
    vr_playback_seek(session, tl_clamp01(p));
}

static void vr_loop_place_in(vr_analysis_ui *ui, float prog, float duration_sec)
{
    ui->loop_enabled = 1;
    ui->loop_in = tl_clamp01(prog);
    vr_loop_normalize(ui, duration_sec);
    vr_loop_mark_dirty(ui);
}

static void vr_loop_place_out(vr_analysis_ui *ui, float prog, float duration_sec)
{
    ui->loop_enabled = 1;
    ui->loop_out = tl_clamp01(prog);
    vr_loop_normalize(ui, duration_sec);
    vr_loop_mark_dirty(ui);
}

static void vr_timeline_interact(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session,
                                 const cui_canvas_result *tcr, float *prog, int loop_on)
{
    const cui_rect track = tl_track_rect(tcr->rect);
    const float mx = cui_mouse_pos(ctx).x;
    const float dur = vr_playback_duration_sec(session);

    ui->tl_drag_prev = ui->tl_drag;

    const float min_span = loop_min_span_frac(dur);

    if (ui->tl_drag && !cui_mouse_down(ctx, CUI_MOUSE_LEFT)) {
        if (ui->tl_drag == k_tl_drag_seek) {
            const float frac = tl_frac_from_x(track, mx);
            *prog = frac;
            vr_playback_seek(session, frac);
        } else {
            vr_loop_normalize(ui, dur);
            vr_loop_commit(session, ui);
        }
        ui->tl_drag = k_tl_drag_none;
        ui->tl_drag_saved = 0;
        ui->tl_last_seek_frac = -1.f;
    }

    if (tcr->pressed) {
        ui->tl_drag = tl_pick_drag(ctx, mx, ui->loop_in, ui->loop_out, loop_on, min_span, track,
                                   &ui->tl_loop_move_anchor);
        if (ui->tl_drag == k_tl_drag_loop_in || ui->tl_drag == k_tl_drag_loop_out ||
            ui->tl_drag == k_tl_drag_loop_move) {
            ui->loop_enabled = 1;
            ui->tl_drag_loop_in = ui->loop_in;
            ui->tl_drag_loop_out = ui->loop_out;
            ui->tl_drag_saved = 1;
        }
        if (ui->tl_drag == k_tl_drag_seek)
            ui->tl_last_seek_frac = -1.f;
    }

    if (!ui->tl_drag || !cui_mouse_down(ctx, CUI_MOUSE_LEFT))
        return;

    const float frac = tl_frac_from_x(track, mx);
    if (ui->tl_drag == k_tl_drag_seek) {
        if (fabsf(frac - ui->tl_last_seek_frac) > 0.0002f) {
            *prog = frac;
            vr_playback_seek(session, frac);
            ui->tl_last_seek_frac = frac;
        }
    } else if (ui->tl_drag == k_tl_drag_loop_in) {
        vr_loop_place_in(ui, frac, dur);
    } else if (ui->tl_drag == k_tl_drag_loop_out) {
        vr_loop_place_out(ui, frac, dur);
    } else if (ui->tl_drag == k_tl_drag_loop_move) {
        const float width = ui->loop_out - ui->loop_in;
        float in = frac - ui->tl_loop_move_anchor;
        if (in < 0.f)
            in = 0.f;
        if (in + width > 1.f)
            in = 1.f - width;
        ui->loop_enabled = 1;
        ui->loop_in = in;
        ui->loop_out = in + width;
        vr_loop_mark_dirty(ui);
    }
}

static int spectrum_display_band(const vr_analysis *a, float freq_max_hz)
{
    if (a->warming_up)
        return 1;
    if (freq_max_hz <= 2000.f)
        return 0;
    return 1;
}

void vr_limits_sync_plot(vr_analysis_ui *ui)
{
    if (!ui)
        return;
    if (ui->limits.enabled && ui->plot.follow_analysis_limits) {
        ui->plot.freq_min = ui->limits.freq_min_hz;
        ui->plot.freq_max = ui->limits.freq_max_hz;
    }
}

void vr_monitor_sync_from_analysis(vr_analysis_ui *ui, vr_session *session)
{
    if (!ui || !session)
        return;
    vr_monitor_config cfg;
    vr_monitor_get_config(session, &cfg);
    if (cfg.follow_analysis_limits && ui->limits.enabled) {
        cfg.low_hz = ui->limits.freq_min_hz;
        cfg.high_hz = ui->limits.freq_max_hz;
    }
    if (ui->selected_pattern_id != 0) {
        const vr_pattern *p = pattern_by_id(&ui->patterns, ui->selected_pattern_id);
        if (p) {
            cfg.track_id = p->id;
            cfg.center_hz = p->carrier_hz > 20.f ? p->carrier_hz : p->repetition_hz;
            cfg.bandwidth_hz = p->carrier_hz > 20.f ? cfg.bandwidth_hz : 80.f;
            if (p->kind == VR_PATTERN_IMPULSE_TRAIN && p->repetition_hz > 0.05f)
                cfg.repetition_hz = p->repetition_hz;
            else
                cfg.repetition_hz = 0.f;
        }
    } else {
        cfg.repetition_hz = 0.f;
    }
    vr_monitor_set_config(session, &cfg);
}

static void vr_monitor_draw_transport(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session,
                                      const vr_copy *copy, int analyzer_active)
{
    if (!session || !analyzer_active)
        return;
    if (vr_monitor_rerouted(session))
        vr_monitor_refresh_outputs(session);

    vr_monitor_sync_from_analysis(ui, session);

    vr_monitor_config cfg;
    vr_monitor_get_config(session, &cfg);

    const int ocount = vr_output_device_count(session);
    if (ocount > 0) {
        enum { k_out_max = 32 };
        const char *onames[k_out_max];
        char labels[k_out_max][96];
        const int n = ocount < k_out_max ? ocount : k_out_max;
        int out_dev = vr_monitor_output_device(session);
        if (out_dev < 0 || out_dev >= n)
            out_dev = vr_output_device_default_index(session);
        const int odef = vr_output_device_default_index(session);
        for (int i = 0; i < n; ++i) {
            const char *raw = vr_output_device_name(session, i);
            if (i == odef)
                snprintf(labels[i], sizeof labels[i], "%s %s", copy->monitor_default_tag, raw);
            else
                snprintf(labels[i], sizeof labels[i], "%s", raw);
            onames[i] = labels[i];
        }
        if (cui_select(ctx, copy->monitor_output, onames, n, &out_dev, .width = CUI_PX(200)))
            vr_monitor_set_output_device(session, out_dev);
    }

    int mode = cfg.mode;
    if (mode < VR_MONITOR_OFF)
        mode = VR_MONITOR_BANDPASS;
    if (mode > VR_MONITOR_ENVELOPE)
        mode = VR_MONITOR_ENVELOPE;
    const char *modes[] = {copy->monitor_mode_off,    copy->monitor_mode_raw,
                           copy->monitor_mode_band,  copy->monitor_mode_notch,
                           copy->monitor_mode_track, copy->monitor_mode_envelope};
    if (cui_select(ctx, copy->monitor_mode_label, modes, 6, &mode, .width = CUI_PX(120))) {
        cfg.mode = mode;
        vr_monitor_set_config(session, &cfg);
    }

    if (cui_button(ctx, cfg.ab_filtered ? copy->monitor_ab_filtered : copy->monitor_ab_raw,
                   .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST))
        cfg.ab_filtered = cfg.ab_filtered ? 0 : 1;

    bool follow = cfg.follow_analysis_limits != 0;
    if (cui_checkbox(ctx, copy->monitor_follow_limits, &follow))
        cfg.follow_analysis_limits = follow ? 1 : 0;

    float gain = cfg.gain_db;
    if (cui_slider(ctx, copy->monitor_gain, &gain, -24.f, 6.f))
        cfg.gain_db = gain;

    const int audible = vr_playback_audible(session) != 0;
    if (cui_icon_button(ctx, audible ? CUI_ICON_VOLUME_2 : CUI_ICON_VOLUME_X,
                        .tooltip = copy->play_speakers, .size = CUI_SIZE_SM,
                        .variant = CUI_BUTTON_GHOST,
                        .selected = audible != 0)) {
        vr_playback_set_audible(session, audible ? 0 : 1);
    }

    if (cfg.mode == VR_MONITOR_BANDPASS || cfg.mode == VR_MONITOR_ENVELOPE
        || (cfg.follow_analysis_limits && ui->limits.enabled)) {
        cui_textf(ctx, "%.0f–%.0f Hz", cfg.low_hz, cfg.high_hz);
    } else if (cfg.mode == VR_MONITOR_TRACK || cfg.mode == VR_MONITOR_NOTCH) {
        cui_textf(ctx, "%.0f Hz", cfg.center_hz);
    }
    if (cfg.mode == VR_MONITOR_ENVELOPE && cfg.repetition_hz > 0.05f)
        cui_textf(ctx, "@ %.2f Hz", cfg.repetition_hz);

    vr_monitor_set_config(session, &cfg);
}

static void vr_limits_push_if_dirty(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session)
{
    (void)ctx;
    vr_limits_clamp(&ui->limits, vr_limits_nyquist_hz());
    if (vr_limits_equal(&ui->limits, &ui->limits_applied))
        return;
    vr_analysis_set_limits(session, &ui->limits);
    ui->limits_applied = ui->limits;
}

static void vr_limits_panel_fields(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session,
                                   const vr_copy *copy)
{
    (void)session;
    bool en = ui->limits.enabled != 0;
    if (cui_checkbox(ctx, "Enabled##lim_en", &en))
        ui->limits.enabled = en ? 1 : 0;
    float f0 = ui->limits.freq_min_hz;
    float f1 = ui->limits.freq_max_hz;
    if (cui_slider(ctx, "Low Hz##lim_f0", &f0, 0.f, 20000.f))
        ui->limits.freq_min_hz = f0;
    const float nyq = vr_limits_nyquist_hz();
    if (cui_slider(ctx, "High Hz##lim_f1", &f1, 20.f, nyq))
        ui->limits.freq_max_hz = f1;
    float lvl = ui->limits.level_min_dbfs;
    if (cui_slider(ctx, "Min level (dBFS)##lim_lvl", &lvl, -100.f, -20.f))
        ui->limits.level_min_dbfs = lvl;
    float snr = ui->limits.snr_min_db;
    if (cui_slider(ctx, "Min SNR (dB)##lim_snr", &snr, 0.f, 40.f))
        ui->limits.snr_min_db = snr;
    bool stable = ui->limits.stable_only != 0;
    if (cui_checkbox(ctx, "Stable patterns only##lim_st", &stable))
        ui->limits.stable_only = stable ? 1 : 0;
    cui_row(ctx, .gap = 4, .wrap = true) {
        if (cui_button(ctx, copy->limits_presets_full, .size = CUI_SIZE_SM,
                       .variant = CUI_BUTTON_GHOST))
            vr_limits_apply_preset(&ui->limits, VR_LIMIT_PRESET_FULL);
        if (cui_button(ctx, copy->limits_presets_mech, .size = CUI_SIZE_SM,
                       .variant = CUI_BUTTON_GHOST))
            vr_limits_apply_preset(&ui->limits, VR_LIMIT_PRESET_MECHANICAL);
        if (cui_button(ctx, copy->limits_presets_whistle, .size = CUI_SIZE_SM,
                       .variant = CUI_BUTTON_GHOST))
            vr_limits_apply_preset(&ui->limits, VR_LIMIT_PRESET_WHISTLE);
        if (cui_button(ctx, copy->limits_presets_impacts, .size = CUI_SIZE_SM,
                       .variant = CUI_BUTTON_GHOST))
            vr_limits_apply_preset(&ui->limits, VR_LIMIT_PRESET_IMPACTS);
    }
    bool follow = ui->plot.follow_analysis_limits != 0;
    if (cui_checkbox(ctx, copy->limits_follow_plots, &follow))
        ui->plot.follow_analysis_limits = follow ? 1 : 0;
    cui_text(ctx, copy->limits_unchanged_note, .size = 10.f, .color = CUI_COLOR_TEXT_SECONDARY);
    bool limits_adv = ui->limits_advanced_open != 0;
    cui_accordion(ctx, copy->limits_advanced, &limits_adv) {
        const char *modes[] = {"Absolute", "Adaptive", "Combined"};
        int mode = ui->limits.threshold_mode;
        cui_select(ctx, "Threshold##lim_mode", modes, 3, &mode, .width = CUI_FILL);
        ui->limits.threshold_mode = mode;
        float r0 = ui->limits.repeat_min_hz;
        float r1 = ui->limits.repeat_max_hz;
        if (cui_slider(ctx, "Repeat min (Hz)##lim_r0", &r0, 0.05f, 100.f))
            ui->limits.repeat_min_hz = r0;
        if (cui_slider(ctx, "Repeat max (Hz)##lim_r1", &r1, 1.f, 500.f))
            ui->limits.repeat_max_hz = r1;
        float jit = ui->limits.max_jitter_pct;
        if (cui_slider(ctx, "Max jitter %##lim_jit", &jit, 0.5f, 30.f))
            ui->limits.max_jitter_pct = jit;
        float cycles = (float)ui->limits.min_cycles;
        if (cui_slider(ctx, "Min cycles##lim_cyc", &cycles, 1.f, 40.f))
            ui->limits.min_cycles = (uint32_t)(cycles + 0.5f);
        if (ui->limits.exclusion_count > 0) {
            cui_textf(ctx, "%u excluded band(s)", (unsigned)ui->limits.exclusion_count);
            if (cui_button(ctx, copy->limits_clear_exclusions, .size = CUI_SIZE_SM,
                           .variant = CUI_BUTTON_GHOST))
                vr_limits_clear_exclusions(&ui->limits);
        }
    }
    ui->limits_advanced_open = limits_adv ? 1 : 0;
}

static void vr_limits_toggle_button(cui_ctx *ctx, vr_analysis_ui *ui, const vr_copy *copy)
{
    if (cui_icon_button(ctx, CUI_ICON_SLIDERS_HORIZONTAL, .tooltip = copy->limits_title,
                        .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST,
                        .selected = ui->limits_panel_open != 0))
        ui->limits_panel_open = ui->limits_panel_open ? 0 : 1;
}

static void vr_limits_draw_side_panel(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session,
                                      const vr_copy *copy)
{
    cui_card(ctx, .width = CUI_PX(320), .height = CUI_FILL, .min_width = 272, .max_width = 360,
             .pad = 12, .gap = 10) {
        cui_row(ctx, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8) {
            cui_column(ctx, .gap = 2) {
                cui_text(ctx, copy->limits_title, .font = CUI_FONT_MEDIUM, .size = 13.f);
                if (ui->limits.enabled) {
                    char band[48];
                    snprintf(band, sizeof band, "%.0f–%.0f Hz", ui->limits.freq_min_hz,
                             ui->limits.freq_max_hz);
                    cui_text(ctx, band, .font = CUI_FONT_MONO, .size = 11.f,
                             .color = CUI_COLOR_ACCENT);
                } else {
                    cui_text(ctx, copy->limits_unchanged_note, .size = 10.f,
                             .color = CUI_COLOR_TEXT_SECONDARY);
                }
            }
            cui_spacer(ctx);
            if (cui_icon_button(ctx, CUI_ICON_X, .tooltip = "Close", .size = CUI_SIZE_SM,
                                .variant = CUI_BUTTON_GHOST))
                ui->limits_panel_open = 0;
        }
        cui_scroll(ctx, .id = "lim_panel", .width = CUI_FILL, .height = CUI_FILL,
                   .fade_edges = true) {
            vr_limits_panel_fields(ctx, ui, session, copy);
        }
        cui_separator(ctx);
        if (cui_button(ctx, "Reset##lim_rst", .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST))
            vr_limits_defaults(&ui->limits);
        vr_limits_push_if_dirty(ctx, ui, session);
        vr_limits_sync_plot(ui);
    }
}

static void vr_waterfall_reset(vr_analysis_ui *ui)
{
    ui->wf_row = 0;
    ui->wf_rows_pushed = 0;
    memset(ui->wf_rows, 0, sizeof ui->wf_rows);
}

typedef struct {
    const float *bins;
    uint32_t bin_count;
    float bin_hz;
    float f0;
    float f1;
    float db0;
    float db1;
    float cursor_hz;
    int show_cursor;
    int show_analysis_limits;
    float limit_f0;
    float limit_f1;
    int limit_drag;
    uint8_t exclusion_count;
    vr_freq_exclusion exclusions[VR_MAX_FREQ_EXCLUSIONS];
} spec_paint;

typedef struct {
    const float (*rows)[512];
    int latest_row;
    int rows_pushed;
    int row_count;
    float f0;
    float f1;
    int show_analysis_limits;
    float limit_f0;
    float limit_f1;
} wf_paint;

typedef struct {
    float samples[256];
    int count;
    float rpm_min;
    float rpm_max;
} rpm_paint;

enum { k_wf_cols = 512, k_rpm_history_cap = 256 };

static float spectrum_cell_db(const float *bins, uint32_t bin_count, float bin_hz, float cf0,
                              float cf1)
{
    const int b0 = (int)(cf0 / bin_hz);
    const int b1 = (int)(cf1 / bin_hz) + 1;
    float mx = -200.f;
    for (int b = b0 < 0 ? 0 : b0; b < b1 && b < (int)bin_count; ++b) {
        if (bins[b] > mx)
            mx = bins[b];
    }
    return mx;
}

static float db_to_heat(float db, float db0, float db1)
{
    if (db1 <= db0)
        return 0.f;
    const float t = (db - db0) / (db1 - db0);
    if (t < 0.f)
        return 0.f;
    if (t > 1.f)
        return 1.f;
    return t;
}

static cui_color heat_color(float u)
{
    if (u < 0.33f) {
        const float t = u / 0.33f;
        return cui_mix(CUI_RGB(0x080c20), CUI_RGB(0x0078c8), t);
    }
    if (u < 0.66f) {
        const float t = (u - 0.33f) / 0.33f;
        return cui_mix(CUI_RGB(0x0078c8), CUI_RGB(0xf0c828), t);
    }
    const float t = (u - 0.66f) / 0.34f;
    return cui_mix(CUI_RGB(0xf0c828), CUI_RGB(0xff5028), t);
}

static void waterfall_push_row(vr_analysis_ui *ui, const float *spec, uint32_t bin_count, float bin_hz,
                               float f0, float f1, float db0, float db1)
{
    if (!spec || bin_count < 4)
        return;
    const int row = ui->wf_row;
    ui->wf_row = (ui->wf_row + 1) % 96;
    if (ui->wf_rows_pushed < 96)
        ui->wf_rows_pushed++;

    for (int c = 0; c < k_wf_cols; ++c) {
        const float cf0 = f0 + (f1 - f0) * (float)c / (float)k_wf_cols;
        const float cf1 = f0 + (f1 - f0) * (float)(c + 1) / (float)k_wf_cols;
        const float db = spectrum_cell_db(spec, bin_count, bin_hz, cf0, cf1);
        ui->wf_rows[row][c] = db_to_heat(db, db0, db1);
    }
}

static void waterfall_draw_row_spans(cui_ctx *ui, float x, float y, float w, float rh,
                                     const float *row, int cols)
{
    int c = 0;
    while (c < cols) {
        const float u = row[c];
        const int q = (int)(u * 31.f + 0.5f);
        int c1 = c + 1;
        while (c1 < cols) {
            const float u2 = row[c1];
            const int q2 = (int)(u2 * 31.f + 0.5f);
            if (q2 != q)
                break;
            ++c1;
        }
        const float x0 = x + w * (float)c / (float)cols;
        const float x1 = x + w * (float)c1 / (float)cols;
        cui_draw_rect(ui, (cui_rect){x0, y, x1 - x0 + 0.5f, rh}, CUI_CORNERS(0), heat_color(u));
        c = c1;
    }
}

typedef struct {
    const float *history;
    int history_count;
    float scale;
} wave_paint;

static float hz_to_x(float hz, float f0, float f1, float x0, float w)
{
    if (f1 <= f0)
        return x0;
    const float t = (hz - f0) / (f1 - f0);
    if (t < 0.f)
        return x0;
    if (t > 1.f)
        return x0 + w;
    return x0 + t * w;
}

static float x_to_hz(float x, float f0, float f1, float x0, float w)
{
    if (w <= 1.f)
        return f0;
    const float t = (x - x0) / w;
    const float u = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return f0 + u * (f1 - f0);
}

enum { k_spec_plot_ml = 42 };

static int spectrum_limit_hit(float mx, float lx0, float lx1, float hit_px)
{
    if (fabsf(mx - lx0) <= hit_px)
        return 1;
    if (fabsf(mx - lx1) <= hit_px)
        return 2;
    return 0;
}

static float db_to_y(float db, float db0, float db1, float y0, float h)
{
    if (db1 <= db0)
        return y0 + h * 0.5f;
    const float t = (db - db0) / (db1 - db0);
    const float c = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return y0 + h - c * h;
}

static void paint_axis_label(cui_ctx *ui, float x, float y, const char *text)
{
    cui_draw_text(ui, CUI_FONT_MONO, 10.f, (cui_vec2){x, y}, CUI_COLOR_TEXT_SECONDARY, text, -1);
}

static void paint_spectrum(cui_ctx *ui, cui_rect rect, void *user)
{
    spec_paint *s = user;
    if (!s)
        return;
    const float db0 = s->db0;
    const float db1 = s->db1;
    const float ml = (float)k_spec_plot_ml;
    const float mb = 18.f;
    const cui_rect plot = {rect.x + ml, rect.y + 2.f, rect.w - ml, rect.h - mb - 2.f};
    if (plot.w < 4.f || plot.h < 4.f)
        return;
    const int max_pts = 2048;
    const int cols = (int)plot.w;
    const int n_pts = cols < max_pts ? cols : max_pts;
    cui_push_clip(ui, rect);
    cui_draw_rect(ui, plot, CUI_CORNERS(0), CUI_COLOR_SURFACE_MUTED);
    const cui_color grid = CUI_COLOR_BORDER_SUBTLE;
    char tick[24];
    for (int g = 0; g < 5; ++g) {
        const float y = plot.y + plot.h * (float)g / 4.f;
        cui_draw_line(ui, (cui_vec2){plot.x, y}, (cui_vec2){plot.x + plot.w, y}, 1.f, grid);
        const float db = db1 - (db1 - db0) * (float)g / 4.f;
        snprintf(tick, sizeof tick, "%.0f", db);
        paint_axis_label(ui, rect.x + 2.f, y - 5.f, tick);
    }
    for (int g = 0; g <= 4; ++g) {
        const float hz = s->f0 + (s->f1 - s->f0) * (float)g / 4.f;
        const float x = plot.x + plot.w * (float)g / 4.f;
        if (hz >= 1000.f)
            snprintf(tick, sizeof tick, "%.1fk", hz / 1000.f);
        else
            snprintf(tick, sizeof tick, "%.0f", hz);
        paint_axis_label(ui, x - 10.f, plot.y + plot.h + 2.f, tick);
    }
    paint_axis_label(ui, plot.x + plot.w - 18.f, plot.y + plot.h + 2.f, "Hz");
    paint_axis_label(ui, rect.x + 2.f, plot.y + 4.f, "dB");
    const int draw_bins =
        s->bins && s->bin_count >= 4 && s->bin_hz > 0.f ? (int)s->bin_count : 0;
    if (draw_bins >= 4) {
        const float plot_y0 = plot.y + 2.f;
        const float plot_h = plot.h - 4.f;
        const float bar_w = plot.w / (float)n_pts + 0.65f;
        const cui_color fill = cui_alpha(CUI_COLOR_ACCENT, 0.35f);
        cui_vec2 pts[2048];
        for (int c = 0; c < n_pts; ++c) {
            const float t0 = (float)c / (float)n_pts;
            const float t1 = (float)(c + 1) / (float)n_pts;
            const float cf0 = s->f0 + (s->f1 - s->f0) * t0;
            const float cf1 = s->f0 + (s->f1 - s->f0) * t1;
            const int b0 = (int)(cf0 / s->bin_hz);
            const int b1 = (int)(cf1 / s->bin_hz) + 1;
            float mx = k_db_silence;
            for (int b = b0 < 0 ? 0 : b0; b < b1 && b < draw_bins; ++b) {
                if (s->bins[b] > mx)
                    mx = s->bins[b];
            }
            if (mx > db1)
                mx = db1;
            const float x = plot.x + plot.w * t0;
            const float y = db_to_y(mx, db0, db1, plot_y0, plot_h);
            const float y_bot = plot_y0 + plot_h;
            const float bh = y_bot - y;
            if (bh > 0.5f)
                cui_draw_rect(ui, (cui_rect){x, y, bar_w, bh}, CUI_CORNERS(0), fill);
            pts[c].x = x + bar_w * 0.5f;
            pts[c].y = y;
        }
        if (n_pts >= 2)
            cui_draw_polyline(ui, pts, n_pts, 1.5f, CUI_COLOR_ACCENT, false);
    }
    for (uint8_t ei = 0; ei < s->exclusion_count && ei < VR_MAX_FREQ_EXCLUSIONS; ++ei) {
        const vr_freq_exclusion *ex = &s->exclusions[ei];
        if (ex->hi_hz <= s->f0 || ex->lo_hz >= s->f1)
            continue;
        const float ex0 = hz_to_x(ex->lo_hz, s->f0, s->f1, plot.x, plot.w);
        const float ex1 = hz_to_x(ex->hi_hz, s->f0, s->f1, plot.x, plot.w);
        cui_draw_rect(ui, (cui_rect){ex0, plot.y, ex1 - ex0, plot.h}, CUI_CORNERS(0),
                      cui_alpha(CUI_COLOR_DANGER, 0.12f));
    }
    if (s->show_analysis_limits) {
        const float lx0 = hz_to_x(s->limit_f0, s->f0, s->f1, plot.x, plot.w);
        const float lx1 = hz_to_x(s->limit_f1, s->f0, s->f1, plot.x, plot.w);
        const float band_x = lx0 < plot.x ? plot.x : lx0;
        const float band_w = (lx1 > plot.x + plot.w ? plot.x + plot.w : lx1) - band_x;
        if (band_w > 1.f)
            cui_draw_rect(ui, (cui_rect){band_x, plot.y, band_w, plot.h}, CUI_CORNERS(0),
                          cui_alpha(CUI_COLOR_ACCENT, 0.07f));
    }
    if (s->show_cursor && s->cursor_hz >= s->f0 && s->cursor_hz <= s->f1) {
        const float cx = hz_to_x(s->cursor_hz, s->f0, s->f1, plot.x, plot.w);
        cui_draw_line(ui, (cui_vec2){cx, plot.y}, (cui_vec2){cx, plot.y + plot.h}, 1.5f,
                      CUI_COLOR_WARNING);
    }
    if (s->show_analysis_limits) {
        const float lx0 = hz_to_x(s->limit_f0, s->f0, s->f1, plot.x, plot.w);
        const float lx1 = hz_to_x(s->limit_f1, s->f0, s->f1, plot.x, plot.w);
        const cui_color lim = cui_alpha(CUI_COLOR_ACCENT, 0.85f);
        const float thick = s->limit_drag ? 2.25f : 1.5f;
        cui_draw_line(ui, (cui_vec2){lx0, plot.y}, (cui_vec2){lx0, plot.y + plot.h}, thick, lim);
        cui_draw_line(ui, (cui_vec2){lx1, plot.y}, (cui_vec2){lx1, plot.y + plot.h}, thick, lim);
        const float cap = 7.f;
        const cui_color cap_c = s->limit_drag ? CUI_COLOR_ACCENT : cui_alpha(CUI_COLOR_ACCENT, 0.9f);
        cui_draw_rect(ui, (cui_rect){lx0 - 2.f, plot.y, 4.f, cap}, CUI_CORNERS(1), cap_c);
        cui_draw_rect(ui, (cui_rect){lx1 - 2.f, plot.y, 4.f, cap}, CUI_CORNERS(1), cap_c);
        cui_draw_rect(ui, (cui_rect){lx0 - 2.f, plot.y + plot.h - cap, 4.f, cap}, CUI_CORNERS(1),
                      cap_c);
        cui_draw_rect(ui, (cui_rect){lx1 - 2.f, plot.y + plot.h - cap, 4.f, cap}, CUI_CORNERS(1),
                      cap_c);
    }
    cui_pop_clip(ui);
}

static void paint_waterfall(cui_ctx *ui, cui_rect rect, void *user)
{
    wf_paint *w = user;
    if (!w || !w->rows || w->rows_pushed <= 0)
        return;
    cui_push_clip(ui, rect);
    cui_draw_rect(ui, rect, CUI_CORNERS(0), CUI_COLOR_SURFACE_MUTED);
    const int max_rows = w->row_count > 0 ? w->row_count : 96;
    const int rows = w->rows_pushed < max_rows ? w->rows_pushed : max_rows;
    const int cols = k_wf_cols;
    const float row_h = rect.h / (float)max_rows;
    const int y0 = max_rows - rows;
    for (int r = 0; r < rows; ++r) {
        const int age = rows - 1 - r;
        const int idx = (w->latest_row - age + max_rows * 8) % max_rows;
        const float y = rect.y + row_h * (float)(y0 + r);
        const float rh = row_h + 0.5f;
        waterfall_draw_row_spans(ui, rect.x, y, rect.w, rh, w->rows[idx], cols);
    }
    if (w->f1 > w->f0) {
        const float mb = 14.f;
        char tick[24];
        for (int g = 0; g <= 4; ++g) {
            const float hz = w->f0 + (w->f1 - w->f0) * (float)g / 4.f;
            const float x = rect.x + rect.w * (float)g / 4.f;
            if (hz >= 1000.f)
                snprintf(tick, sizeof tick, "%.1fk", hz / 1000.f);
            else
                snprintf(tick, sizeof tick, "%.0f", hz);
            paint_axis_label(ui, x - 10.f, rect.y + rect.h - mb, tick);
        }
    }
    if (w->show_analysis_limits && w->f1 > w->f0) {
        const float lx0 =
            rect.x + rect.w * (w->limit_f0 - w->f0) / (w->f1 - w->f0);
        const float lx1 =
            rect.x + rect.w * (w->limit_f1 - w->f0) / (w->f1 - w->f0);
        const cui_color lim = cui_alpha(CUI_COLOR_ACCENT, 0.65f);
        cui_draw_line(ui, (cui_vec2){lx0, rect.y}, (cui_vec2){lx0, rect.y + rect.h}, 1.25f,
                      lim);
        cui_draw_line(ui, (cui_vec2){lx1, rect.y}, (cui_vec2){lx1, rect.y + rect.h}, 1.25f,
                      lim);
    }
    cui_pop_clip(ui);
}

static float rpm_to_y(float rpm, float lo, float hi, float y0, float h)
{
    if (hi <= lo)
        return y0 + h * 0.5f;
    const float t = (rpm - lo) / (hi - lo);
    const float c = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return y0 + h - c * h;
}

static void paint_rpm(cui_ctx *ui, cui_rect rect, void *user)
{
    rpm_paint *p = user;
    if (!p || p->count < 2)
        return;
    const float plot_h = rect.h;
    const float ml = 42.f;
    const cui_rect plot = {rect.x + ml, rect.y, rect.w - ml, plot_h};
    if (plot.w < 8.f || plot.h < 8.f)
        return;
    cui_push_clip(ui, rect);
    cui_draw_rect(ui, plot, CUI_CORNERS(0), CUI_COLOR_SURFACE_MUTED);
    const float lo = p->rpm_min;
    const float hi = p->rpm_max;
    const cui_color grid = CUI_COLOR_BORDER_SUBTLE;
    char tick[24];
    for (int g = 0; g < 5; ++g) {
        const float y = plot.y + plot.h * (float)g / 4.f;
        cui_draw_line(ui, (cui_vec2){plot.x, y}, (cui_vec2){plot.x + plot.w, y}, 1.f, grid);
        const float rpm = hi - (hi - lo) * (float)g / 4.f;
        snprintf(tick, sizeof tick, "%.0f", rpm);
        paint_axis_label(ui, rect.x + 2.f, y - 5.f, tick);
    }
    paint_axis_label(ui, rect.x + 2.f, plot.y + 4.f, "RPM");
    cui_vec2 pts[k_rpm_history_cap];
    const int n = p->count < k_rpm_history_cap ? p->count : k_rpm_history_cap;
    for (int i = 0; i < n; ++i) {
        const float t = (float)i / (float)(n > 1 ? n - 1 : 1);
        pts[i].x = plot.x + t * plot.w;
        pts[i].y = rpm_to_y(p->samples[i], lo, hi, plot.y + 2.f, plot.h - 4.f);
    }
    cui_draw_polyline(ui, pts, n, 1.75f, CUI_COLOR_ACCENT, false);
    if (n > 0)
        cui_draw_circle(ui, pts[n - 1], 3.f, CUI_COLOR_ACCENT);
    cui_pop_clip(ui);
}

static void spectrum_build_vis(vr_analysis_ui *ui, const float *src, uint32_t bin_count)
{
    if (!ui || !src || bin_count == 0)
        return;
    const uint32_t n =
        bin_count < VR_SPECTRUM_MAX_BINS ? bin_count : (uint32_t)VR_SPECTRUM_MAX_BINS;
    const float sm = ui->plot.spectrum_smooth;
    if (sm <= 0.001f) {
        memcpy(ui->spectrum_vis, src, sizeof(float) * n);
        ui->spectrum_vis_ready = 1;
        return;
    }
    const float keep = sm * 0.95f;
    const float blend = 1.f - keep;
    if (!ui->spectrum_vis_ready) {
        memcpy(ui->spectrum_vis, src, sizeof(float) * n);
        ui->spectrum_vis_ready = 1;
        return;
    }
    for (uint32_t i = 0; i < n; ++i)
        ui->spectrum_vis[i] = ui->spectrum_vis[i] * keep + src[i] * blend;
}

static const char *pattern_kind_label(const vr_copy *copy, int kind)
{
    switch (kind) {
    case VR_PATTERN_IMPULSE_TRAIN:
        return copy->pattern_impulse;
    case VR_PATTERN_MODULATION:
        return copy->pattern_modulation;
    default:
        return copy->pattern_tone;
    }
}

static float pattern_stability_pct(const vr_pattern *p)
{
    if (!p)
        return 0.f;
    if (p->kind == VR_PATTERN_IMPULSE_TRAIN)
        return p->jitter_pct < 100.f ? (100.f - p->jitter_pct) : 0.f;
    if (p->carrier_hz > 1.f) {
        const float rel = p->frequency_std_hz / p->carrier_hz;
        return rel < 1.f ? (1.f - rel) * 100.f : 0.f;
    }
    return p->presence_ratio * 100.f;
}

static float pattern_duration_sec(const vr_pattern *p)
{
    if (!p || p->last_sample <= p->first_sample)
        return 0.f;
    return (float)(p->last_sample - p->first_sample) / (float)VR_ANALYSIS_SAMPLE_RATE;
}

static const vr_pattern *pattern_by_id(const vr_pattern_snapshot *snap, uint64_t id)
{
    if (!snap || id == 0)
        return NULL;
    for (uint32_t i = 0; i < snap->pattern_count && i < VR_MAX_PATTERNS; ++i) {
        if (snap->patterns[i].id == id)
            return &snap->patterns[i];
    }
    return NULL;
}

static void rpm_push_sample(vr_analysis_ui *ui, float rpm, int valid)
{
    if (!ui || !valid || rpm <= 0.f)
        return;
    ui->rpm_history[ui->rpm_history_pos] = rpm;
    ui->rpm_history_pos = (ui->rpm_history_pos + 1) % k_rpm_history_cap;
    if (ui->rpm_history_count < k_rpm_history_cap)
        ui->rpm_history_count++;
}

typedef struct {
    vr_session *session;
    vr_analysis_ui *ui;
    int loop_on;
} tl_paint;

static void draw_loop_bracket(cui_ctx *ui, float x, float y0, float y1, int left, int active)
{
    const float arm = 6.f;
    const float handle_w = active ? 4.f : 3.f;
    const cui_color col = CUI_COLOR_WARNING;
    const cui_rect handle = left ? (cui_rect){x - handle_w * 0.5f, y0, handle_w, y1 - y0}
                                 : (cui_rect){x - handle_w * 0.5f, y0, handle_w, y1 - y0};
    cui_draw_rect(ui, handle, CUI_CORNERS(2), cui_alpha(col, active ? 1.f : 0.85f));
    if (left) {
        cui_draw_line(ui, (cui_vec2){x + arm, y0}, (cui_vec2){x + handle_w * 0.5f, y0}, 1.5f, col);
        cui_draw_line(ui, (cui_vec2){x + arm, y1}, (cui_vec2){x + handle_w * 0.5f, y1}, 1.5f, col);
    } else {
        cui_draw_line(ui, (cui_vec2){x - arm, y0}, (cui_vec2){x - handle_w * 0.5f, y0}, 1.5f, col);
        cui_draw_line(ui, (cui_vec2){x - arm, y1}, (cui_vec2){x - handle_w * 0.5f, y1}, 1.5f, col);
    }
}

static void paint_timeline(cui_ctx *ui, cui_rect rect, void *user)
{
    tl_paint *t = user;
    if (!t || !t->session || !t->ui)
        return;
    const float loop_in = t->ui->loop_in;
    const float loop_out = t->ui->loop_out;
    const int drag = t->ui->tl_drag;
    cui_push_clip(ui, rect);
    const cui_rect track = tl_track_rect(rect);
    cui_draw_rect(ui, track, CUI_CORNERS(3), CUI_COLOR_SURFACE_MUTED);
    const float dur = vr_playback_duration_sec(t->session);
    const float min_span = loop_min_span_frac(dur);
    if (t->loop_on && loop_out > loop_in + min_span) {
        const float x0 = track.x + track.w * loop_in;
        const float x1 = track.x + track.w * loop_out;
        cui_draw_rect(ui, (cui_rect){x0, track.y, x1 - x0, track.h}, CUI_CORNERS(2),
                      cui_alpha(CUI_COLOR_ACCENT, drag == k_tl_drag_loop_move ? 0.35f : 0.22f));
        draw_loop_bracket(ui, x0, track.y, track.y + track.h, 1, drag == k_tl_drag_loop_in);
        draw_loop_bracket(ui, x1, track.y, track.y + track.h, 0, drag == k_tl_drag_loop_out);
    }
    float prog = vr_playback_progress(t->session);
    if (prog < 0.f)
        prog = 0.f;
    if (prog > 1.f)
        prog = 1.f;
    const float px = track.x + track.w * prog;
    cui_draw_line(ui, (cui_vec2){px, track.y - 2.f}, (cui_vec2){px, track.y + track.h + 2.f},
                  2.f, CUI_COLOR_FOREGROUND);
    cui_pop_clip(ui);
}

static void paint_waveform(cui_ctx *ui, cui_rect rect, void *user)
{
    wave_paint *w = user;
    if (!w || !w->history || w->history_count < 2)
        return;
    cui_push_clip(ui, rect);
    cui_vec2 pts[VR_HISTORY];
    const int n = w->history_count < VR_HISTORY ? w->history_count : VR_HISTORY;
    const float mid = rect.y + rect.h * 0.5f;
    const float half = rect.h * 0.45f;
    const float gain = w->scale > 0.1f ? w->scale : 1.f;
    for (int i = 0; i < n; ++i) {
        const float t = (float)i / (float)(n > 1 ? n - 1 : 1);
        pts[i].x = rect.x + t * rect.w;
        float amp = w->history[i] * gain;
        if (amp > 1.f)
            amp = 1.f;
        if (amp < -1.f)
            amp = -1.f;
        pts[i].y = mid - amp * half;
    }
    cui_draw_polyline(ui, pts, n, 1.5f, CUI_COLOR_ACCENT, false);
    cui_draw_line(ui, (cui_vec2){rect.x, mid}, (cui_vec2){rect.x + rect.w, mid}, 1.f,
                  CUI_COLOR_BORDER_SUBTLE);
    cui_pop_clip(ui);
}

void vr_analysis_ui_reset(vr_analysis_ui *ui)
{
    memset(ui, 0, sizeof *ui);
    ui->view = VR_VIEW_SPECTRUM;
    ui->plot.freq_min = 0.f;
    ui->plot.freq_max = 200.f;
    ui->plot.db_min = -100.f;
    ui->plot.db_max = -20.f;
    ui->plot.harmonic_order = 1;
    ui->plot.pinned_cursor = 0;
    ui->plot.wave_scale = 5.f;
    ui->plot.spectrum_smooth = 0.35f;
    ui->spectrum_was_warming = 1;
    ui->spectrum_display_bin_hz = k_spec_full_bin_hz;
    ui->spectrum_display_bin_count = 0;
    ui->display_band = 1;
    ui->spectrum_snap_band = -1;
    vr_limits_defaults(&ui->limits);
    ui->limits_applied = ui->limits;
    ui->plot.follow_analysis_limits = 0;
    ui->limits_drag = 0;
    ui->spec_context_hz = 0.f;
    for (uint32_t i = 0; i < VR_SPECTRUM_MAX_BINS; ++i) {
        ui->spectrum[i] = k_db_silence;
        ui->spectrum_hold[i] = k_db_silence;
        ui->spectrum_vis[i] = k_db_silence;
    }
    ui->wf_freq_min = ui->plot.freq_min;
    ui->wf_freq_max = ui->plot.freq_max;
    ui->wf_db_min = ui->plot.db_min;
    ui->wf_db_max = ui->plot.db_max;
    ui->loop_enabled = 0;
    ui->loop_in = 0.f;
    ui->loop_out = 1.f;
    ui->tl_drag = k_tl_drag_none;
    ui->tl_last_seek_frac = -1.f;
}

static void vr_sync_check_wf_range(vr_analysis_ui *ui)
{
    const int same_freq =
        ui->plot.freq_min == ui->wf_freq_min && ui->plot.freq_max == ui->wf_freq_max;
    const int same_db = ui->plot.db_min == ui->wf_db_min && ui->plot.db_max == ui->wf_db_max;
    if (same_freq && same_db)
        return;
    ui->wf_freq_min = ui->plot.freq_min;
    ui->wf_freq_max = ui->plot.freq_max;
    ui->wf_db_min = ui->plot.db_min;
    ui->wf_db_max = ui->plot.db_max;
    vr_waterfall_reset(ui);
}

void vr_analysis_ui_sync(vr_analysis_ui *ui, vr_session *session, int analyzer_active)
{
    if (!analyzer_active) {
        info_stats_reset(&ui->info_stats);
        ui->info_stats_generation = 0;
    }
    if (!ui->frozen)
        vr_limits_sync_plot(ui);
    vr_sync_check_wf_range(ui);
    if (ui->frozen)
        return;
    ui->plot.harmonic_order = vr_analysis_harmonic_order(session);
    if (!vr_analysis_read(session, &ui->analysis))
        return;

    {
        vr_pattern_snapshot ps;
        if (vr_analysis_read_patterns(session, &ps))
            ui->patterns = ps;
    }

    const int band = spectrum_display_band(&ui->analysis, ui->plot.freq_max);
    if (band != ui->display_band) {
        ui->display_band = band;
        ui->spectrum_generation = 0;
        ui->spectrum_vis_ready = 0;
        ui->peak_hold_ready = 0;
        ui->spectrum_acquired = 0;
        vr_waterfall_reset(ui);
    }
    const int warming = ui->analysis.warming_up != 0;
    if (warming != ui->spectrum_was_warming) {
        ui->spectrum_vis_ready = 0;
        ui->spectrum_was_warming = warming;
    }

    float bin_hz = k_spec_full_bin_hz;
    uint32_t bin_count = (uint32_t)k_spec_display_bins;
    uint64_t gen = 0;
    if (!vr_analysis_read_spectrum(session, band, ui->spectrum, VR_SPECTRUM_MAX_BINS, &gen,
                                   &bin_hz, &bin_count))
        return;
    ui->spectrum_display_bin_hz = bin_hz > 0.f ? bin_hz : k_spec_full_bin_hz;
    const uint32_t spec_bins = bin_count < VR_SPECTRUM_MAX_BINS ? bin_count : VR_SPECTRUM_MAX_BINS;
    ui->spectrum_display_bin_count = spec_bins;
    ui->spectrum_acquired = spec_bins >= 4 ? 1 : 0;
    if (gen == ui->spectrum_generation && band == ui->spectrum_snap_band) {
        if (!ui->spectrum_vis_ready && spec_bins >= 4) {
            const float *plot_spec = ui->peak_hold ? ui->spectrum_hold : ui->spectrum;
            spectrum_build_vis(ui, plot_spec, spec_bins);
        }
        return;
    }
    if (gen == 0 && spec_bins < 4)
        return;

    ui->spectrum_generation = gen;
    ui->spectrum_snap_band = band;

    if (gen != ui->info_stats_generation && spec_bins >= 4 && !ui->analysis.warming_up) {
        vr_frame_peak_stats frame;
        frame_peak_stats(ui, ui->spectrum, spec_bins, ui->spectrum_display_bin_hz, &frame);
        info_stats_push(&ui->info_stats, &frame);
        ui->info_stats_generation = gen;
    }

    if (ui->peak_hold) {
        if (!ui->peak_hold_ready) {
            for (uint32_t i = 0; i < spec_bins; ++i)
                ui->spectrum_hold[i] = ui->spectrum[i];
            ui->peak_hold_ready = 1;
        } else {
            for (uint32_t i = 0; i < spec_bins; ++i) {
                if (ui->spectrum[i] > ui->spectrum_hold[i])
                    ui->spectrum_hold[i] = ui->spectrum[i];
            }
        }
    } else {
        memcpy(ui->spectrum_hold, ui->spectrum, sizeof(float) * spec_bins);
        ui->peak_hold_ready = 1;
    }

    const float *plot_spec = ui->peak_hold ? ui->spectrum_hold : ui->spectrum;
    spectrum_build_vis(ui, plot_spec, spec_bins);
    rpm_push_sample(ui, ui->analysis.rpm, ui->analysis.rpm_valid);
    waterfall_push_row(ui, ui->spectrum, spec_bins, ui->spectrum_display_bin_hz, ui->plot.freq_min,
                       ui->plot.freq_max, ui->plot.db_min, ui->plot.db_max);
}

void vr_analysis_ui_input(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session,
                          const vr_levels *levels, int library_mode)
{
    (void)library_mode;
    if (cui_wants_keyboard(ctx))
        return;

    const int playback = vr_playback_loaded(session) != 0;
    const int mods = cui_key_mods(ctx);
    const int big = (mods & CUI_MOD_SHIFT) != 0;
    const float dur = playback ? vr_playback_duration_sec(session) : 0.f;

    if (cui_key_pressed(ctx, CUI_KEY_ESCAPE)) {
        if (ui->limits_panel_open) {
            ui->limits_panel_open = 0;
            return;
        }
        if (ui->tl_drag) {
            if (ui->tl_drag_saved && ui->tl_drag != k_tl_drag_seek) {
                ui->loop_in = ui->tl_drag_loop_in;
                ui->loop_out = ui->tl_drag_loop_out;
                ui->loop_dirty = 0;
            }
            ui->tl_drag = k_tl_drag_none;
            ui->tl_drag_saved = 0;
        }
        ui->plot.cursor_hz = 0.f;
        ui->plot.pinned_cursor = 0;
        return;
    }

    if (cui_key_pressed(ctx, CUI_KEY_SPACE)) {
        if (playback)
            vr_playback_set_paused(session, !vr_playback_paused(session));
        else if (levels) {
            ui->frozen = !ui->frozen;
            if (ui->frozen)
                ui->freeze_levels = *levels;
        }
        return;
    }

    if (playback) {
        if (cui_key_pressed(ctx, CUI_KEY_HOME))
            vr_playback_seek(session, 0.f);
        if (cui_key_pressed(ctx, CUI_KEY_END))
            vr_playback_seek(session, 1.f);
        if (cui_key_pressed(ctx, CUI_KEY_LEFT))
            vr_seek_delta_sec(session, big ? -10.f : -1.f);
        if (cui_key_pressed(ctx, CUI_KEY_RIGHT))
            vr_seek_delta_sec(session, big ? 10.f : 1.f);
        if (cui_key_pressed(ctx, CUI_KEY_L)) {
            ui->loop_enabled = ui->loop_enabled ? 0 : 1;
            vr_loop_mark_dirty(ui);
            vr_loop_commit(session, ui);
        }
        if (cui_key_pressed(ctx, CUI_KEY_I) && !(mods & CUI_MOD_CTRL)) {
            vr_loop_place_in(ui, vr_playback_progress(session), dur);
            vr_loop_commit(session, ui);
        }
        if (cui_key_pressed(ctx, CUI_KEY_O) && !(mods & CUI_MOD_CTRL)) {
            vr_loop_place_out(ui, vr_playback_progress(session), dur);
            vr_loop_commit(session, ui);
        }
    }

    if (cui_key_pressed(ctx, CUI_KEY_H)) {
        ui->peak_hold = !ui->peak_hold;
        ui->peak_hold_ready = 0;
        vr_analysis_set_peak_hold(session, ui->peak_hold);
    }
    if (cui_key_pressed(ctx, CUI_KEY_1))
        ui->view = VR_VIEW_WAVEFORM;
    if (cui_key_pressed(ctx, CUI_KEY_2))
        ui->view = VR_VIEW_SPECTRUM;
    if (cui_key_pressed(ctx, CUI_KEY_3))
        ui->view = VR_VIEW_WATERFALL;
    if (cui_key_pressed(ctx, CUI_KEY_4))
        ui->view = VR_VIEW_RPM;
    if (cui_key_pressed(ctx, CUI_KEY_5))
        ui->view = VR_VIEW_TRACKING;
    if (cui_key_pressed(ctx, CUI_KEY_MINUS))
        ui->plot.freq_max = ui->plot.freq_max > 80.f ? ui->plot.freq_max * 0.8f : ui->plot.freq_max;
    if (cui_key_pressed(ctx, CUI_KEY_EQUAL))
        ui->plot.freq_max = ui->plot.freq_max < 20000.f ? ui->plot.freq_max * 1.25f : ui->plot.freq_max;
}

void vr_analysis_context_draw(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session,
                              const vr_copy *copy, const vr_levels *levels)
{
    (void)session;
    (void)levels;
    if (ui->plot.harmonic_order < 1)
        ui->plot.harmonic_order = 1;

    vr_limits_sync_plot(ui);
    cui_row(ctx, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_END) {
        vr_limits_toggle_button(ctx, ui, copy);
        switch (ui->view) {
        case VR_VIEW_WAVEFORM: {
            char scale_lbl[48];
            snprintf(scale_lbl, sizeof scale_lbl, "%s##vr_wscale", copy->wave_scale);
            float ws = ui->plot.wave_scale;
            if (cui_slider(ctx, scale_lbl, &ws, 1.f, 30.f))
                ui->plot.wave_scale = ws;
            cui_textf(ctx, "%.1f×", ui->plot.wave_scale);
            break;
        }
        case VR_VIEW_SPECTRUM:
        case VR_VIEW_WATERFALL: {
            if (cui_button(ctx, "200 Hz##fr_200", .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST)) {
                ui->plot.follow_analysis_limits = 0;
                ui->plot.freq_min = 0.f;
                ui->plot.freq_max = 200.f;
            }
            if (cui_button(ctx, "1 kHz##fr_1000", .size = CUI_SIZE_SM,
                           .variant = CUI_BUTTON_GHOST)) {
                ui->plot.follow_analysis_limits = 0;
                ui->plot.freq_min = 0.f;
                ui->plot.freq_max = 1000.f;
            }
            if (cui_button(ctx, "5 kHz##fr_5000", .size = CUI_SIZE_SM,
                           .variant = CUI_BUTTON_GHOST)) {
                ui->plot.follow_analysis_limits = 0;
                ui->plot.freq_min = 0.f;
                ui->plot.freq_max = 5000.f;
            }
            if (cui_button(ctx, "Full##fr_full", .size = CUI_SIZE_SM,
                           .variant = CUI_BUTTON_GHOST)) {
                ui->plot.follow_analysis_limits = 0;
                ui->plot.freq_min = 0.f;
                ui->plot.freq_max = 20000.f;
            }
            char smooth_lbl[48];
            snprintf(smooth_lbl, sizeof smooth_lbl, "%s##vr_spec_smooth", copy->spectrum_smooth);
            float sm = ui->plot.spectrum_smooth;
            if (cui_slider(ctx, smooth_lbl, &sm, 0.f, 1.f)) {
                ui->plot.spectrum_smooth = sm;
                ui->spectrum_vis_ready = 0;
            }
            cui_textf(ctx, "%.0f–%.0f Hz", ui->plot.freq_min, ui->plot.freq_max);
            if (ui->peak_hold)
                cui_text(ctx, copy->peak_hold_on, .color = CUI_COLOR_TEXT_SECONDARY, .size = 11.f);
            break;
        }
        case VR_VIEW_TRACKING:
            cui_textf(ctx, "%u %s", ui->patterns.pattern_count, copy->tracking_patterns);
            cui_textf(ctx, "%s  %.0f s", copy->tracking_window, ui->patterns.observation_sec);
            break;
        case VR_VIEW_RPM: {
            float harm = (float)ui->plot.harmonic_order;
            char harm_lbl[48];
            snprintf(harm_lbl, sizeof harm_lbl, "%s##vr_harm", copy->harmonic_order);
            if (cui_slider(ctx, harm_lbl, &harm, 1.f, 12.f)) {
                ui->plot.harmonic_order = (int)(harm + 0.5f);
                vr_analysis_set_harmonic_order(session, ui->plot.harmonic_order);
            }
            cui_textf(ctx, "÷ %d", ui->plot.harmonic_order);
            break;
        }
        }
    }
}

void vr_analysis_plot_draw(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session,
                           const vr_copy *copy, const vr_levels *levels, int analyzer_active)
{
    if (!analyzer_active) {
        cui_column(ctx, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER,
                   .justify = CUI_JUSTIFY_CENTER) {
            cui_text(ctx, copy->graph_idle, .color = CUI_COLOR_TEXT_SECONDARY);
        }
        return;
    }

    const vr_levels *plot_levels = ui->frozen ? &ui->freeze_levels : levels;
    const int warming =
        (ui->view == VR_VIEW_WAVEFORM && plot_levels->history_count < 2) ||
        (ui->view == VR_VIEW_RPM && ui->analysis.warming_up) ||
        ((ui->view == VR_VIEW_SPECTRUM || ui->view == VR_VIEW_WATERFALL) && !ui->spectrum_acquired);
    const float *spec_src = ui->spectrum;
    if (ui->spectrum_vis_ready)
        spec_src = ui->spectrum_vis;
    else if (ui->peak_hold && ui->peak_hold_ready)
        spec_src = ui->spectrum_hold;

    const int info_ready = ui->info_stats.primed != 0 && !ui->analysis.warming_up;

    cui_row(ctx, .width = CUI_FILL, .height = CUI_FILL, .gap = 8, .min_height = 160,
            .align = CUI_ALIGN_STRETCH) {
        if (ui->view != VR_VIEW_TRACKING)
            vr_info_rail_draw(ctx, ui, levels, copy, info_ready, analyzer_active);
        cui_column(ctx, .width = CUI_FILL, .height = CUI_FILL, .gap = 0, .min_width = 200,
                   .min_height = 140) {
            switch (ui->view) {
        case VR_VIEW_WAVEFORM: {
            wave_paint wp = {.history = plot_levels->history,
                             .history_count = plot_levels->history_count,
                             .scale = ui->plot.wave_scale};
            cui_canvas(ctx, "Plot##wave", CUI_FILL, CUI_FILL, paint_waveform, &wp, sizeof wp);
            break;
        }
        case VR_VIEW_SPECTRUM: {
            spec_paint sp = {.bins = spec_src,
                             .bin_count = ui->spectrum_display_bin_count,
                             .bin_hz = ui->spectrum_display_bin_hz,
                             .f0 = ui->plot.freq_min,
                             .f1 = ui->plot.freq_max,
                             .db0 = ui->plot.db_min,
                             .db1 = ui->plot.db_max,
                             .cursor_hz = ui->plot.cursor_hz,
                             .show_cursor =
                                 ui->plot.pinned_cursor || ui->plot.cursor_hz > 0.f ? 1 : 0,
                             .show_analysis_limits = ui->limits.enabled && !warming,
                             .limit_f0 = ui->limits.freq_min_hz,
                             .limit_f1 = ui->limits.freq_max_hz,
                             .limit_drag = ui->limits_drag,
                             .exclusion_count = ui->limits.exclusion_count};
            memcpy(sp.exclusions, ui->limits.exclusions, sizeof sp.exclusions);
            const float ml = (float)k_spec_plot_ml;
            cui_canvas_result cvr =
                cui_canvas(ctx, "Plot##spec", CUI_FILL, CUI_FILL, paint_spectrum, &sp, sizeof sp);
            if (!warming && cvr.rect.w > ml + 8.f) {
                    const float plot_x = cvr.rect.x + ml;
                    const float plot_w = cvr.rect.w - ml;
                    const cui_vec2 mp = ui->limits_drag ? cui_mouse_pos(ctx) : cvr.mouse;
                    const float hit_px = 10.f;
                    int handle = 0;
                    if (ui->limits.enabled) {
                        const float lx0 =
                            hz_to_x(ui->limits.freq_min_hz, ui->plot.freq_min, ui->plot.freq_max,
                                    plot_x, plot_w);
                        const float lx1 =
                            hz_to_x(ui->limits.freq_max_hz, ui->plot.freq_min, ui->plot.freq_max,
                                    plot_x, plot_w);
                        handle = spectrum_limit_hit(mp.x, lx0, lx1, hit_px);
                    }
                    if (cvr.pressed && handle)
                        ui->limits_drag = handle;
                    if (ui->limits.enabled && ui->limits_drag &&
                        cui_mouse_down(ctx, CUI_MOUSE_LEFT)) {
                        const float hz = x_to_hz(mp.x, ui->plot.freq_min, ui->plot.freq_max, plot_x,
                                                 plot_w);
                        if (ui->limits_drag == 1) {
                            ui->limits.freq_min_hz = hz;
                            if (ui->limits.freq_min_hz > ui->limits.freq_max_hz - 20.f)
                                ui->limits.freq_min_hz = ui->limits.freq_max_hz - 20.f;
                        } else {
                            ui->limits.freq_max_hz = hz;
                            if (ui->limits.freq_max_hz < ui->limits.freq_min_hz + 20.f)
                                ui->limits.freq_max_hz = ui->limits.freq_min_hz + 20.f;
                        }
                        vr_limits_clamp(&ui->limits, vr_limits_nyquist_hz());
                        vr_limits_push_if_dirty(ctx, ui, session);
                        vr_limits_sync_plot(ui);
                    } else if (!cui_mouse_down(ctx, CUI_MOUSE_LEFT))
                        ui->limits_drag = 0;
                    if (cvr.hovered && cui_mouse_clicked(ctx, CUI_MOUSE_RIGHT)) {
                        ui->spec_context_hz =
                            x_to_hz(cui_mouse_pos(ctx).x, ui->plot.freq_min, ui->plot.freq_max,
                                    plot_x, plot_w);
                    }
                    if ((cvr.clicked || (cvr.pressed && !handle && !ui->limits_drag))) {
                        const float t = (cvr.mouse.x - cvr.rect.x - ml) / plot_w;
                        const float u = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
                        ui->plot.cursor_hz =
                            ui->plot.freq_min + u * (ui->plot.freq_max - ui->plot.freq_min);
                        ui->plot.pinned_cursor = 1;
                    }
                }
                cui_context_menu(ctx, "SpecCtx##vr") {
                    float hz = ui->spec_context_hz;
                    if (hz <= 0.f)
                        hz = ui->plot.cursor_hz;
                    if (cui_menu_item(ctx, copy->limits_ignore_freq)) {
                        vr_limits_add_exclusion(&ui->limits, hz, 0.f, 0);
                        vr_limits_push_if_dirty(ctx, ui, session);
                    }
                    if (cui_menu_item(ctx, copy->limits_ignore_harmonics)) {
                        vr_limits_add_exclusion(&ui->limits, hz, 0.f, 1);
                        vr_limits_push_if_dirty(ctx, ui, session);
                    }
                    if (ui->limits.exclusion_count > 0 &&
                        cui_menu_item(ctx, copy->limits_clear_exclusions))
                        vr_limits_clear_exclusions(&ui->limits);
                    vr_limits_push_if_dirty(ctx, ui, session);
                }
            break;
        }
        case VR_VIEW_WATERFALL: {
            if (!warming) {
                const int latest =
                    ui->wf_rows_pushed == 0 ? 0 : (ui->wf_row + 95) % 96;
                wf_paint wp = {.rows = ui->wf_rows,
                               .latest_row = latest,
                               .rows_pushed = ui->wf_rows_pushed,
                               .row_count = 96,
                               .f0 = ui->plot.freq_min,
                               .f1 = ui->plot.freq_max,
                               .show_analysis_limits = ui->limits.enabled,
                               .limit_f0 = ui->limits.freq_min_hz,
                               .limit_f1 = ui->limits.freq_max_hz};
                cui_canvas(ctx, "Plot##wf", CUI_FILL, CUI_FILL, paint_waterfall, &wp, sizeof wp);
            }
            break;
        }
        case VR_VIEW_TRACKING: {
            if (ui->patterns.pattern_count == 0) {
                cui_text(ctx, copy->tracking_none, .color = CUI_COLOR_TEXT_SECONDARY);
                break;
            }
            if (ui->selected_pattern_id == 0 && ui->patterns.pattern_count > 0)
                ui->selected_pattern_id = ui->patterns.patterns[0].id;
            cui_column(ctx, .width = CUI_FILL, .height = CUI_FILL, .gap = 6) {
                cui_row(ctx, .width = CUI_FILL, .gap = 8) {
                    cui_text(ctx, "Pattern", .font = CUI_FONT_MONO, .size = 10.f,
                             .color = CUI_COLOR_TEXT_SECONDARY);
                    cui_text(ctx, "Frequency", .font = CUI_FONT_MONO, .size = 10.f,
                             .color = CUI_COLOR_TEXT_SECONDARY);
                    cui_text(ctx, copy->tracking_stability, .font = CUI_FONT_MONO, .size = 10.f,
                             .color = CUI_COLOR_TEXT_SECONDARY);
                    cui_text(ctx, copy->tracking_duration, .font = CUI_FONT_MONO, .size = 10.f,
                             .color = CUI_COLOR_TEXT_SECONDARY);
                }
                for (uint32_t i = 0; i < ui->patterns.pattern_count && i < VR_MAX_PATTERNS; ++i) {
                    const vr_pattern *p = &ui->patterns.patterns[i];
                    char row_lbl[160];
                    char freq[32];
                    char stab[24];
                    char dur[24];
                    if (p->kind == VR_PATTERN_IMPULSE_TRAIN)
                        snprintf(freq, sizeof freq, "%.2f Hz", p->repetition_hz);
                    else
                        snprintf(freq, sizeof freq, "%.0f Hz", p->carrier_hz);
                    snprintf(stab, sizeof stab, "%.1f%%", pattern_stability_pct(p));
                    snprintf(dur, sizeof dur, "%.1f s", pattern_duration_sec(p));
                    snprintf(row_lbl, sizeof row_lbl,
                             "%s   %s   %s   %s##ptr_%08x%08x", pattern_kind_label(copy, p->kind),
                             freq, stab, dur, (unsigned)(p->id >> 32), (unsigned)p->id);
                    const int sel = ui->selected_pattern_id == p->id;
                    if (cui_button(ctx, row_lbl, .variant = sel ? CUI_BUTTON_PRIMARY : CUI_BUTTON_GHOST,
                                   .size = CUI_SIZE_SM))
                        ui->selected_pattern_id = p->id;
                }
                const vr_pattern *sel = pattern_by_id(&ui->patterns, ui->selected_pattern_id);
                if (sel) {
                    cui_card(ctx, .width = CUI_FILL) {
                        cui_text(ctx, pattern_kind_label(copy, sel->kind), .font = CUI_FONT_MONO);
                        if (sel->kind == VR_PATTERN_IMPULSE_TRAIN) {
                            cui_textf(ctx, "Repetition  %.2f Hz  ·  %.1f ms interval",
                                      sel->repetition_hz, sel->period_ms);
                            cui_textf(ctx, "Jitter  %.2f ms  (%.2f%%)", sel->jitter_ms,
                                      sel->jitter_pct);
                            cui_textf(ctx, "Events  %u", sel->event_count);
                        } else if (sel->kind == VR_PATTERN_MODULATION) {
                            cui_textf(ctx, "Carrier  %.1f Hz  ±%.2f Hz", sel->carrier_hz,
                                      sel->frequency_std_hz);
                            if (sel->repetition_hz > 0.05f)
                                cui_textf(ctx, "Modulation  %.2f Hz", sel->repetition_hz);
                        } else {
                            cui_textf(ctx, "Frequency  %.1f Hz  ±%.2f Hz", sel->carrier_hz,
                                      sel->frequency_std_hz);
                        }
                        if (sel->shaft_order > 0.05f && sel->kind != VR_PATTERN_IMPULSE_TRAIN)
                            cui_textf(ctx, "Shaft order  %.2f×", sel->shaft_order);
                        cui_textf(ctx, "Level  %.1f dBFS  ·  SNR  %.1f dB", sel->rms_dbfs,
                                  sel->snr_db);
                        cui_textf(ctx, "Presence  %.0f%%  ·  %.1f s observed",
                                  sel->presence_ratio * 100.f, pattern_duration_sec(sel));
                        cui_textf(ctx, "Score  %.0f%%", sel->confidence * 100.f);
                        bool pinned = sel->pinned != 0;
                        if (cui_checkbox(ctx, "Pin track##pat_pin", &pinned))
                            vr_analysis_set_pattern_pinned(session, sel->id, pinned ? 1 : 0);
                        if (cui_button(ctx, copy->play_speakers, .size = CUI_SIZE_SM,
                                       .variant = CUI_BUTTON_GHOST)) {
                            vr_monitor_config mcfg;
                            vr_monitor_get_config(session, &mcfg);
                            mcfg.mode = VR_MONITOR_TRACK;
                            mcfg.track_id = sel->id;
                            mcfg.center_hz =
                                sel->carrier_hz > 20.f ? sel->carrier_hz : sel->repetition_hz;
                            vr_monitor_set_config(session, &mcfg);
                            vr_playback_set_audible(session, 1);
                        }
                        if (sel->stable)
                            cui_text(ctx, "Stable", .color = CUI_COLOR_ACCENT);
                    }
                }
            }
            break;
        }
        case VR_VIEW_RPM: {
            rpm_paint rp = {0};
            if (ui->rpm_history_count > 0) {
                const int count = ui->rpm_history_count;
                rp.rpm_min = ui->rpm_history[0];
                rp.rpm_max = ui->rpm_history[0];
                for (int i = 0; i < count; ++i) {
                    const int idx =
                        (ui->rpm_history_pos - count + i + k_rpm_history_cap) % k_rpm_history_cap;
                    const float v = ui->rpm_history[idx];
                    rp.samples[i] = v;
                    if (v < rp.rpm_min)
                        rp.rpm_min = v;
                    if (v > rp.rpm_max)
                        rp.rpm_max = v;
                }
                rp.count = count;
                const float pad = (rp.rpm_max - rp.rpm_min) * 0.12f;
                rp.rpm_min -= pad > 50.f ? pad : 50.f;
                rp.rpm_max += pad > 50.f ? pad : 50.f;
                if (rp.rpm_min < 0.f)
                    rp.rpm_min = 0.f;
            } else {
                rp.rpm_min = 300.f;
                rp.rpm_max = 12000.f;
            }
            cui_canvas(ctx, "Plot##rpm", CUI_FILL, CUI_FILL, paint_rpm, &rp, sizeof rp);
            break;
        }
        }
            if (warming)
                cui_text(ctx, copy->warming_up, .color = CUI_COLOR_TEXT_SECONDARY);
        }
        if (ui->limits_panel_open)
            vr_limits_draw_side_panel(ctx, ui, session, copy);
    }
}

static void draw_transport_meter(cui_ctx *ctx, const char *db_label, float meter_peak)
{
    cui_text(ctx, db_label, .font = CUI_FONT_MONO, .size = 11.f,
             .color = meter_peak >= 1.f ? CUI_COLOR_DANGER : CUI_COLOR_FOREGROUND, .nowrap = true);
    cui_level_meter(ctx, "Level##vu", &meter_peak, 1, .horizontal = true, .scale = false,
                    .segmented = true, .length = 168.f, .thickness = 8.f);
}

void vr_transport_draw(cui_ctx *ctx, vr_analysis_ui *ui, vr_session *session, const vr_copy *copy,
                       const vr_levels *levels, int library_mode)
{
    const int analyzer_active = vr_running(session) || vr_playback_loaded(session);
    float peak = levels->peak;
    if (!isfinite(peak) || peak < 0.f)
        peak = 0.f;
    const float db = peak > 0.00001f ? 20.f * log10f(levels->peak) : -100.f;
    float meter_peak = peak > 1.f ? 1.f : peak;
    char db_label[32];
    snprintf(db_label, sizeof db_label, "%.1f dBFS", db);

    if (library_mode && vr_playback_loaded(session)) {
        float prog = vr_playback_progress(session);
        const int paused = vr_playback_paused(session);
        const float dur = vr_playback_duration_sec(session);
        if (!ui->loop_synced || (!ui->tl_drag && !ui->loop_dirty)) {
            ui->loop_in = vr_playback_loop_in(session);
            ui->loop_out = vr_playback_loop_out(session);
            ui->loop_enabled = vr_playback_loop_enabled(session);
            ui->loop_synced = 1;
        }

        cui_column(ctx, .width = CUI_FILL, .gap = 4) {
            cui_row(ctx, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
                if (cui_icon_button(ctx, CUI_ICON_SKIP_BACK, .tooltip = "Start", .size = CUI_SIZE_SM,
                                    .variant = CUI_BUTTON_GHOST))
                    vr_playback_seek(session, 0.f);
                if (cui_icon_button(ctx, CUI_ICON_CHEVRONS_LEFT, .tooltip = "Back 5s",
                                    .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST))
                    vr_seek_delta_sec(session, -5.f);
                if (cui_icon_button(ctx, paused ? CUI_ICON_PLAY : CUI_ICON_PAUSE,
                                    .tooltip = paused ? "Play" : "Pause", .size = CUI_SIZE_SM,
                                    .variant = CUI_BUTTON_GHOST))
                    vr_playback_set_paused(session, paused ? 0 : 1);
                if (cui_icon_button(ctx, CUI_ICON_CHEVRONS_RIGHT, .tooltip = "Forward 5s",
                                    .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST))
                    vr_seek_delta_sec(session, 5.f);
                if (cui_icon_button(ctx, CUI_ICON_SKIP_FORWARD, .tooltip = "End", .size = CUI_SIZE_SM,
                                    .variant = CUI_BUTTON_GHOST))
                    vr_playback_seek(session, 1.f);

                char time_buf[40];
                snprintf(time_buf, sizeof time_buf, "%.1f / %.1f s",
                         vr_playback_position_sec(session), dur);
                cui_text(ctx, time_buf, .font = CUI_FONT_MONO, .size = 11.f, .nowrap = true);

                bool loop = ui->loop_enabled != 0;
                if (cui_checkbox(ctx, copy->loop_enable, &loop)) {
                    ui->loop_enabled = loop ? 1 : 0;
                    if (loop && ui->loop_out < ui->loop_in + loop_min_span_frac(dur)) {
                        vr_loop_place_in(ui, prog, dur);
                        vr_loop_place_out(ui, tl_clamp01(prog + loop_min_span_frac(dur)), dur);
                    }
                    vr_loop_mark_dirty(ui);
                    vr_loop_commit(session, ui);
                }

                vr_monitor_draw_transport(ctx, ui, session, copy, analyzer_active);
                draw_transport_meter(ctx, db_label, meter_peak);
            }

            tl_paint tp = {.session = session, .ui = ui, .loop_on = ui->loop_enabled};
            const cui_canvas_opts tl_opts = {.focusable = true, .component_input = true};
            cui_canvas_result tcr =
                cui_canvas_ex(ctx, "Timeline##scrub", CUI_FILL, CUI_PX(44), paint_timeline, &tp,
                              sizeof tp, &tl_opts);
            ui->timeline_widget_id = cui_last_id(ctx);
            vr_timeline_interact(ctx, ui, session, &tcr, &prog, ui->loop_enabled);
            if (!ui->tl_drag)
                vr_loop_commit(session, ui);

            if (ui->loop_enabled && dur > 0.f) {
                char range_buf[48];
                snprintf(range_buf, sizeof range_buf, "%.1f – %.1f s", ui->loop_in * dur,
                         ui->loop_out * dur);
                cui_text(ctx, range_buf, .font = CUI_FONT_MONO, .size = 10.f,
                         .color = CUI_COLOR_TEXT_SECONDARY);
            }
        }
        return;
    }

    cui_row(ctx, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER, .pad_y = 2) {
        if (!library_mode) {
            const double sec = (double)ui->analysis.sample_index / 48000.0;
            cui_textf(ctx, "Live  %.1f s", sec);
        }
        vr_monitor_draw_transport(ctx, ui, session, copy, analyzer_active);
        cui_spacer(ctx);
        draw_transport_meter(ctx, db_label, meter_peak);
    }
}