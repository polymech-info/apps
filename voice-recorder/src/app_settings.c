#include "app_settings.h"

#include "analysis_limits.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_int(const char *body, const char *key, int fallback)
{
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(body, pat);
    if (!p)
        return fallback;
    p = strchr(p, ':');
    if (!p)
        return fallback;
    return (int)strtol(p + 1, NULL, 10);
}

static void json_escape_string(const char *in, char *out, size_t cap)
{
    if (!out || cap == 0)
        return;
    out[0] = 0;
    if (!in)
        return;
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 2 < cap; ++i) {
        const char c = in[i];
        if (c == '"' || c == '\\') {
            if (j + 3 >= cap)
                break;
            out[j++] = '\\';
        }
        out[j++] = c;
    }
    out[j] = 0;
}

static void read_string(const char *body, const char *key, char *out, size_t cap)
{
    if (!out || cap == 0)
        return;
    out[0] = 0;
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(body, pat);
    if (!p)
        return;
    p = strchr(p, ':');
    if (!p)
        return;
    ++p;
    while (*p == ' ' || *p == '\t')
        ++p;
    if (*p != '"')
        return;
    ++p;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < cap) {
        if (*p == '\\' && p[1]) {
            ++p;
            if (*p == 'n')
                out[i++] = '\n';
            else
                out[i++] = *p;
            ++p;
            continue;
        }
        out[i++] = *p++;
    }
    out[i] = 0;
}

static float read_float(const char *body, const char *key, float fallback)
{
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(body, pat);
    if (!p)
        return fallback;
    p = strchr(p, ':');
    if (!p)
        return fallback;
    return (float)strtod(p + 1, NULL);
}

void vr_settings_defaults(vr_persisted_settings *s)
{
    memset(s, 0, sizeof *s);
    s->lang = 0;
    s->source = VR_SOURCE_MIC;
    s->device = 0;
    s->view = VR_VIEW_SPECTRUM;
    s->theme = CUI_THEME_DARK;
    s->accent = CUI_ACCENT_NEUTRAL;
    s->playback_preset = 3;
    s->speakers = 1;
    s->loop_in = 0.f;
    s->loop_out = 1.f;
    s->freq_min = 0.f;
    s->freq_max = 200.f;
    s->db_min = -100.f;
    s->db_max = -20.f;
    s->harmonic_order = 1;
    s->wave_scale = 5.f;
    s->spectrum_smooth = 0.35f;
    s->window_w = 1040;
    s->window_h = 820;
    s->window_state = CUI_WINDOW_NORMAL;
    vr_limits_defaults(&s->limits);
    s->limits_follow_plots = 0;
    s->output_device = 0;
    s->monitor_mode = VR_MONITOR_BANDPASS;
    s->monitor_gain_db = -6.f;
    s->monitor_ab_filtered = 1;
    s->monitor_follow_limits = 1;
    s->speakers = 0;
    s->input_device_mic[0] = 0;
    s->input_device_loopback[0] = 0;
    s->output_device_name[0] = 0;
}

bool vr_settings_load(vr_persisted_settings *s)
{
    vr_settings_defaults(s);
    FILE *f = fopen(VR_SETTINGS_FILENAME, "rb");
    if (!f)
        return false;
    char body[8192];
    const size_t n = fread(body, 1, sizeof body - 1, f);
    fclose(f);
    if (n == 0)
        return false;
    body[n] = 0;

    s->lang = read_int(body, "lang", s->lang);
    s->source = read_int(body, "source", s->source);
    s->device = read_int(body, "device", s->device);
    s->view = read_int(body, "view", s->view);
    s->theme = read_int(body, "theme", s->theme);
    s->accent = read_int(body, "accent", s->accent);
    s->translucent = read_int(body, "translucent", s->translucent);
    s->playback_preset = read_int(body, "playback_preset", s->playback_preset);
    s->speakers = read_int(body, "speakers", s->speakers);
    s->loop_enabled = read_int(body, "loop_enabled", s->loop_enabled);
    s->loop_in = read_float(body, "loop_in", s->loop_in);
    s->loop_out = read_float(body, "loop_out", s->loop_out);
    s->freq_min = read_float(body, "freq_min", s->freq_min);
    s->freq_max = read_float(body, "freq_max", s->freq_max);
    s->db_min = read_float(body, "db_min", s->db_min);
    s->db_max = read_float(body, "db_max", s->db_max);
    s->harmonic_order = read_int(body, "harmonic_order", s->harmonic_order);
    s->wave_scale = read_float(body, "wave_scale", s->wave_scale);
    s->spectrum_smooth = read_float(body, "spectrum_smooth", s->spectrum_smooth);
    s->peak_hold = read_int(body, "peak_hold", s->peak_hold);
    s->window_w = read_int(body, "window_w", s->window_w);
    s->window_h = read_int(body, "window_h", s->window_h);
    s->window_x = read_int(body, "window_x", s->window_x);
    s->window_y = read_int(body, "window_y", s->window_y);
    s->window_state = read_int(body, "window_state", s->window_state);
    s->has_window = read_int(body, "has_window", 0);
    s->limits.enabled = read_int(body, "limits_enabled", s->limits.enabled);
    s->limits.freq_min_hz = read_float(body, "limits_freq_min_hz", s->limits.freq_min_hz);
    s->limits.freq_max_hz = read_float(body, "limits_freq_max_hz", s->limits.freq_max_hz);
    s->limits.level_min_dbfs =
        read_float(body, "limits_level_min_dbfs", s->limits.level_min_dbfs);
    s->limits.snr_min_db = read_float(body, "limits_snr_min_db", s->limits.snr_min_db);
    s->limits.threshold_mode =
        read_int(body, "limits_threshold_mode", s->limits.threshold_mode);
    s->limits.repeat_min_hz =
        read_float(body, "limits_repeat_min_hz", s->limits.repeat_min_hz);
    s->limits.repeat_max_hz =
        read_float(body, "limits_repeat_max_hz", s->limits.repeat_max_hz);
    s->limits.min_cycles = (uint32_t)read_int(body, "limits_min_cycles", (int)s->limits.min_cycles);
    s->limits.max_jitter_pct =
        read_float(body, "limits_max_jitter_pct", s->limits.max_jitter_pct);
    s->limits.stable_only = read_int(body, "limits_stable_only", s->limits.stable_only);
    s->limits_follow_plots = read_int(body, "limits_follow_plots", s->limits_follow_plots);
    s->limits.exclusion_count =
        (uint8_t)read_int(body, "limits_exclusion_count", (int)s->limits.exclusion_count);
    if (s->limits.exclusion_count > VR_MAX_FREQ_EXCLUSIONS)
        s->limits.exclusion_count = VR_MAX_FREQ_EXCLUSIONS;
    for (int i = 0; i < (int)VR_MAX_FREQ_EXCLUSIONS; ++i) {
        char key[48];
        vr_freq_exclusion *ex = &s->limits.exclusions[i];
        snprintf(key, sizeof key, "limits_ex%u_lo", (unsigned)i);
        ex->lo_hz = read_float(body, key, ex->lo_hz);
        snprintf(key, sizeof key, "limits_ex%u_hi", (unsigned)i);
        ex->hi_hz = read_float(body, key, ex->hi_hz);
        snprintf(key, sizeof key, "limits_ex%u_harm", (unsigned)i);
        ex->ignore_harmonics = read_int(body, key, ex->ignore_harmonics);
    }
    vr_limits_clamp(&s->limits, vr_limits_nyquist_hz());
    s->output_device = read_int(body, "output_device", s->output_device);
    s->monitor_mode = read_int(body, "monitor_mode", s->monitor_mode);
    s->monitor_gain_db = read_float(body, "monitor_gain_db", s->monitor_gain_db);
    s->monitor_ab_filtered = read_int(body, "monitor_ab_filtered", s->monitor_ab_filtered);
    s->monitor_follow_limits =
        read_int(body, "monitor_follow_limits", s->monitor_follow_limits);
    read_string(body, "input_device_mic", s->input_device_mic, sizeof s->input_device_mic);
    read_string(body, "input_device_loopback", s->input_device_loopback,
                sizeof s->input_device_loopback);
    read_string(body, "output_device_name", s->output_device_name, sizeof s->output_device_name);
    return true;
}

void vr_settings_save(const vr_persisted_settings *s)
{
    FILE *f = fopen(VR_SETTINGS_FILENAME, "wb");
    if (!f)
        return;
    fprintf(f,
            "{\n"
            "  \"lang\": %d,\n"
            "  \"source\": %d,\n"
            "  \"device\": %d,\n"
            "  \"view\": %d,\n"
            "  \"theme\": %d,\n"
            "  \"accent\": %d,\n"
            "  \"translucent\": %d,\n"
            "  \"playback_preset\": %d,\n"
            "  \"speakers\": %d,\n"
            "  \"loop_enabled\": %d,\n"
            "  \"loop_in\": %.6g,\n"
            "  \"loop_out\": %.6g,\n"
            "  \"freq_min\": %.6g,\n"
            "  \"freq_max\": %.6g,\n"
            "  \"db_min\": %.6g,\n"
            "  \"db_max\": %.6g,\n"
            "  \"harmonic_order\": %d,\n"
            "  \"wave_scale\": %.6g,\n"
            "  \"spectrum_smooth\": %.6g,\n"
            "  \"peak_hold\": %d,\n"
            "  \"window_w\": %d,\n"
            "  \"window_h\": %d,\n"
            "  \"window_x\": %d,\n"
            "  \"window_y\": %d,\n"
            "  \"window_state\": %d,\n"
            "  \"has_window\": %d,\n"
            "  \"limits_enabled\": %d,\n"
            "  \"limits_freq_min_hz\": %.6g,\n"
            "  \"limits_freq_max_hz\": %.6g,\n"
            "  \"limits_level_min_dbfs\": %.6g,\n"
            "  \"limits_snr_min_db\": %.6g,\n"
            "  \"limits_threshold_mode\": %d,\n"
            "  \"limits_repeat_min_hz\": %.6g,\n"
            "  \"limits_repeat_max_hz\": %.6g,\n"
            "  \"limits_min_cycles\": %u,\n"
            "  \"limits_max_jitter_pct\": %.6g,\n"
            "  \"limits_stable_only\": %d,\n"
            "  \"limits_follow_plots\": %d,\n"
            "  \"limits_exclusion_count\": %u,\n"
            "  \"output_device\": %d,\n"
            "  \"monitor_mode\": %d,\n"
            "  \"monitor_gain_db\": %.6g,\n"
            "  \"monitor_ab_filtered\": %d,\n"
            "  \"monitor_follow_limits\": %d",
            s->lang, s->source, s->device, s->view, s->theme, s->accent, s->translucent,
            s->playback_preset, s->speakers, s->loop_enabled, s->loop_in, s->loop_out, s->freq_min,
            s->freq_max, s->db_min, s->db_max, s->harmonic_order, s->wave_scale, s->spectrum_smooth,
            s->peak_hold,
            s->window_w, s->window_h, s->window_x, s->window_y, s->window_state, s->has_window,
            s->limits.enabled, s->limits.freq_min_hz, s->limits.freq_max_hz,
            s->limits.level_min_dbfs, s->limits.snr_min_db, s->limits.threshold_mode,
            s->limits.repeat_min_hz, s->limits.repeat_max_hz, s->limits.min_cycles,
            s->limits.max_jitter_pct, s->limits.stable_only, s->limits_follow_plots,
            (unsigned)s->limits.exclusion_count, s->output_device, s->monitor_mode,
            s->monitor_gain_db, s->monitor_ab_filtered, s->monitor_follow_limits);
    for (int i = 0; i < (int)VR_MAX_FREQ_EXCLUSIONS; ++i) {
        const vr_freq_exclusion *ex = &s->limits.exclusions[i];
        fprintf(f, ",\n  \"limits_ex%d_lo\": %.6g,\n  \"limits_ex%d_hi\": %.6g,\n"
                "  \"limits_ex%d_harm\": %d",
                i, ex->lo_hz, i, ex->hi_hz, i, ex->ignore_harmonics);
    }
    char esc[VR_DEVICE_NAME_MAX * 2];
    json_escape_string(s->input_device_mic, esc, sizeof esc);
    fprintf(f, ",\n  \"input_device_mic\": \"%s\"", esc);
    json_escape_string(s->input_device_loopback, esc, sizeof esc);
    fprintf(f, ",\n  \"input_device_loopback\": \"%s\"", esc);
    json_escape_string(s->output_device_name, esc, sizeof esc);
    fprintf(f, ",\n  \"output_device_name\": \"%s\"", esc);
    fprintf(f, "\n}\n");
    fclose(f);
}

int vr_settings_resolve_input_device(vr_session *session, int source,
                                     const vr_persisted_settings *s)
{
    if (!s)
        return 0;
    if (source == VR_SOURCE_RECORDING)
        return s->device >= 0 ? s->device : 0;
    if (!session)
        return s->device >= 0 ? s->device : 0;
    const int loopback = source == VR_SOURCE_LOOPBACK;
    const char *want =
        loopback ? s->input_device_loopback : s->input_device_mic;
    const int by_name = vr_device_index_by_name(session, loopback, want);
    if (by_name >= 0)
        return by_name;
    const int count = vr_device_count(session, loopback);
    if (s->device >= 0 && s->device < count)
        return s->device;
    return count > 0 ? 0 : 0;
}

void vr_settings_apply(vr_persisted_settings *s, int *lang, int *source, int *device,
                       int *source_seen, vr_analysis_ui *analysis, pm_chrome *chrome,
                       vr_session *session, cui_app_desc *desc)
{
    if (!s || !analysis || !desc)
        return;
    if (s->lang < 0 || s->lang >= vr_lang_count())
        s->lang = 0;
    if (s->source < 0 || s->source > VR_SOURCE_RECORDING)
        s->source = VR_SOURCE_MIC;
    if (s->view < 0 || s->view > VR_VIEW_TRACKING)
        s->view = VR_VIEW_SPECTRUM;
    if (s->theme != CUI_THEME_LIGHT && s->theme != CUI_THEME_DARK)
        s->theme = CUI_THEME_DARK;
    if (s->loop_out < s->loop_in + 0.01f)
        s->loop_out = s->loop_in + 0.05f;
    if (s->loop_out > 1.f)
        s->loop_out = 1.f;
    if (s->harmonic_order < 1)
        s->harmonic_order = 1;
    if (s->wave_scale < 0.1f)
        s->wave_scale = 1.f;

    *lang = s->lang;
    *source = s->source;
    if (session)
        *device = vr_settings_resolve_input_device(session, s->source, s);
    else
        *device = s->device;
    *source_seen = s->source;

    analysis->view = (vr_view)s->view;
    analysis->plot.freq_min = s->freq_min;
    analysis->plot.freq_max = s->freq_max;
    analysis->plot.db_min = s->db_min;
    analysis->plot.db_max = s->db_max;
    analysis->plot.harmonic_order = s->harmonic_order;
    analysis->plot.wave_scale = s->wave_scale;
    analysis->plot.spectrum_smooth = s->spectrum_smooth;
    if (analysis->plot.spectrum_smooth < 0.f)
        analysis->plot.spectrum_smooth = 0.f;
    if (analysis->plot.spectrum_smooth > 1.f)
        analysis->plot.spectrum_smooth = 1.f;
    analysis->spectrum_vis_ready = 0;
    analysis->peak_hold = s->peak_hold != 0;
    analysis->loop_enabled = s->loop_enabled;
    analysis->loop_in = s->loop_in;
    analysis->loop_out = s->loop_out;

    analysis->limits = s->limits;
    analysis->limits_applied = s->limits;
    analysis->plot.follow_analysis_limits = s->limits_follow_plots;
    vr_limits_sync_plot(analysis);

    if (chrome)
        chrome->translucent = s->translucent != 0;

    if (session) {
        const int pcount = vr_playback_preset_count();
        int preset = s->playback_preset;
        if (preset < 0)
            preset = 0;
        if (preset >= pcount)
            preset = pcount - 1;
        vr_playback_set_preset(session, preset);
        vr_playback_set_audible(session, s->speakers ? 1 : 0);
        vr_analysis_set_peak_hold(session, analysis->peak_hold);
        vr_analysis_set_harmonic_order(session, analysis->plot.harmonic_order);
        vr_playback_set_loop(session, analysis->loop_enabled, analysis->loop_in, analysis->loop_out);
        vr_analysis_set_limits(session, &analysis->limits);
        vr_monitor_refresh_outputs(session);
        vr_monitor_config mcfg;
        vr_monitor_get_config(session, &mcfg);
        mcfg.mode = s->monitor_mode;
        mcfg.gain_db = s->monitor_gain_db;
        mcfg.ab_filtered = s->monitor_ab_filtered;
        mcfg.follow_analysis_limits = s->monitor_follow_limits;
        mcfg.muted = s->speakers ? 0 : 1;
        if (mcfg.mode == VR_MONITOR_OFF && !mcfg.muted)
            mcfg.mode = VR_MONITOR_BANDPASS;
        vr_monitor_set_config(session, &mcfg);
        if (s->output_device_name[0])
            vr_monitor_set_preferred_output_name(session, s->output_device_name);
        else
            vr_monitor_set_output_device(session, s->output_device);
        if (s->source == VR_SOURCE_RECORDING)
            vr_recordings_refresh(session);
    }

    desc->theme = (cui_theme_mode)s->theme;
    desc->accent = (cui_accent)s->accent;
    desc->width = s->window_w > 400 ? s->window_w : 1040;
    desc->height = s->window_h > 400 ? s->window_h : 820;
    desc->min_width = 680;
    desc->min_height = 700;
}

void vr_settings_capture(const vr_persisted_settings *prev, vr_persisted_settings *s, int lang,
                         int source, int device, const vr_analysis_ui *analysis,
                         const pm_chrome *chrome, vr_session *session,
                         const cui_window_placement *win, cui_theme_mode theme)
{
    (void)prev;
    if (!s || !analysis)
        return;

    s->lang = lang;
    s->source = source;
    s->device = device;
    s->view = (int)analysis->view;
    s->theme = (int)theme;
    s->translucent = chrome && chrome->translucent ? 1 : 0;
    if (session) {
        s->playback_preset = vr_playback_preset(session);
        s->speakers = vr_playback_audible(session);
    }
    s->loop_enabled = analysis->loop_enabled;
    s->loop_in = analysis->loop_in;
    s->loop_out = analysis->loop_out;
    s->freq_min = analysis->plot.freq_min;
    s->freq_max = analysis->plot.freq_max;
    s->db_min = analysis->plot.db_min;
    s->db_max = analysis->plot.db_max;
    s->harmonic_order = analysis->plot.harmonic_order;
    s->wave_scale = analysis->plot.wave_scale;
    s->spectrum_smooth = analysis->plot.spectrum_smooth;
    s->peak_hold = analysis->peak_hold != 0 ? 1 : 0;
    s->limits = analysis->limits;
    s->limits_follow_plots = analysis->plot.follow_analysis_limits;
    if (session && source != VR_SOURCE_RECORDING) {
        const int loopback = source == VR_SOURCE_LOOPBACK;
        const char *iname = vr_device_name(session, loopback, device);
        char *dest = loopback ? s->input_device_loopback : s->input_device_mic;
        if (iname && iname[0])
            snprintf(dest, VR_DEVICE_NAME_MAX, "%s", iname);
    }
    if (session) {
        vr_monitor_config mcfg;
        vr_monitor_get_config(session, &mcfg);
        s->output_device = vr_monitor_output_device(session);
        const char *oname = vr_output_device_name(session, s->output_device);
        if (oname && oname[0])
            snprintf(s->output_device_name, VR_DEVICE_NAME_MAX, "%s", oname);
        s->monitor_mode = mcfg.mode;
        s->monitor_gain_db = mcfg.gain_db;
        s->monitor_ab_filtered = mcfg.ab_filtered;
        s->monitor_follow_limits = mcfg.follow_analysis_limits;
        s->speakers = vr_playback_audible(session);
    }

    if (win) {
        s->window_w = win->width;
        s->window_h = win->height;
        s->window_x = win->x;
        s->window_y = win->y;
        s->window_state = (int)win->state;
        s->has_window = 1;
    }
}