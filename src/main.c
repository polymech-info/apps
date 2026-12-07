#include "analysis_view.h"
#include "app_settings.h"
#include "i18n.h"
#include "session.h"
#include "chrome.h"

#include <cui/cui.h>
#include <cui/cui_app.h>
#include <cui/cui_icons.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#define ARRAY_COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define MAX_INPUTS 64
#define MAX_SPEEDS 6

typedef struct {
    vr_session *session;
    int lang;
    int source;
    int source_seen;
    int device;
    vr_levels levels;
    const char *lang_names[8];
    const char *sources[3];
    const char *views[5];
    pm_chrome chrome;
    vr_analysis_ui analysis_ui;
    vr_persisted_settings settings;
    int theme_synced;
} app;

static int busy_now(const app *a)
{
    return vr_running(a->session) || vr_playback_active(a->session) || vr_recording(a->session);
}

static int analyzer_active(const app *a)
{
    return vr_running(a->session) || vr_playback_loaded(a->session);
}

static const char *status_of(const app *a, const vr_copy *copy)
{
    if (vr_playback_active(a->session))
        return copy->playing_file;
    if (vr_recording(a->session))
        return copy->recording;
    if (vr_running(a->session))
        return copy->listening;
    return copy->idle;
}

static int bounded_count(int n, int max)
{
    return n < 0 ? 0 : (n > max ? max : n);
}

static const char *file_name(const char *path)
{
    const char *name = path;
    for (const char *p = path; *p; ++p)
        if (*p == '/' || *p == '\\')
            name = p + 1;
    return *name ? name : path;
}

static void bind_copy(app *a, const vr_copy *copy)
{
    a->sources[0] = copy->microphone;
    a->sources[1] = copy->loopback;
    a->sources[2] = copy->recording_library;
    a->views[0] = copy->view_waveform;
    a->views[1] = copy->view_spectrum;
    a->views[2] = copy->view_waterfall;
    a->views[3] = copy->view_rpm;
    a->views[4] = copy->view_tracking;
}

static void draw_header(cui_ctx *ui, app *a, const vr_copy *copy)
{
    const int recording = vr_recording(a->session) != 0;
    cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8) {
        cui_heading(ui, copy->title, 2);
        cui_spacer(ui);
        if (recording) {
            cui_row(ui, .gap = 4, .align = CUI_ALIGN_CENTER) {
                cui_text(ui, CUI_ICON_CIRCLE, .color = CUI_COLOR_DANGER);
                cui_text(ui, copy->recording, .font = CUI_FONT_MEDIUM, .color = CUI_COLOR_DANGER);
            }
        } else {
            cui_text(ui, status_of(a, copy), .font = CUI_FONT_MEDIUM,
                     .color = busy_now(a) ? CUI_COLOR_ACCENT : CUI_COLOR_TEXT_SECONDARY);
        }
        if (cui_icon_button(ui, CUI_ICON_SETTINGS, .tooltip = copy->settings, .size = CUI_SIZE_SM,
                            .variant = CUI_BUTTON_GHOST))
            cui_popover_toggle(ui, "Settings##vr");
        pm_chrome_controls(ui, &a->chrome, copy->translucent);
    }
    cui_popover(ui, "Settings##vr", .width = 280) {
        const int n = bounded_count(vr_lang_count(), ARRAY_COUNT(a->lang_names));
        if (n > 0) {
            char lang_lbl[48];
            snprintf(lang_lbl, sizeof lang_lbl, "%s##vr_lang", copy->language);
            cui_select(ui, lang_lbl, a->lang_names, n, &a->lang, .width = CUI_FILL);
        }
        cui_text(ui, copy->capture_format, .color = CUI_COLOR_TEXT_SECONDARY, .size = 11.f);
    }
}

static int draw_source_toolbar(cui_ctx *ui, app *a, const vr_copy *copy, int *refresh_out)
{
    const int busy = busy_now(a);
    const int live = a->source != VR_SOURCE_RECORDING;

    cui_push_disabled(ui, busy);
    cui_segmented(ui, "Source##mode", a->sources, ARRAY_COUNT(a->sources), &a->source,
                  .size = CUI_SIZE_SM);
    cui_pop_disabled(ui);

    if (a->source != a->source_seen) {
        a->source_seen = a->source;
        if (a->source == VR_SOURCE_RECORDING)
            vr_recordings_refresh(a->session);
        else
            a->device =
                vr_settings_resolve_input_device(a->session, a->source, &a->settings);
    }

    const int count =
        bounded_count(live ? vr_device_count(a->session, a->source) : vr_recording_count(a->session),
                      MAX_INPUTS);
    if (live) {
        if (a->device < 0 || a->device >= count)
            a->device =
                vr_settings_resolve_input_device(a->session, a->source, &a->settings);
    } else if (a->device < 0 || a->device >= count) {
        a->device = 0;
    }

    cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 6) {
        if (count == 0) {
            cui_text(ui, live ? copy->no_device : copy->no_recordings,
                     .color = CUI_COLOR_TEXT_SECONDARY, .size = 11.f);
        } else {
            const char *names[MAX_INPUTS];
            for (int i = 0; i < count; ++i)
                names[i] = live ? vr_device_name(a->session, a->source, i)
                                : vr_recording_name(a->session, i);
            const char *sel_id = live ? "Input##device" : "Take##recording";
            cui_select(ui, sel_id, names, count, &a->device, .width = CUI_FILL, .disabled = busy);
        }
        if (cui_icon_button(ui, CUI_ICON_REFRESH_CW, .tooltip = copy->refresh, .size = CUI_SIZE_SM,
                            .variant = CUI_BUTTON_GHOST, .disabled = busy))
            *refresh_out = 1;
        if (!live &&
            cui_button(ui, copy->open_wav, .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST,
                       .disabled = busy)) {
            char path[4096];
            if (cui_app_file_dialog(NULL,
                                    &(cui_file_dialog_opts){.kind = CUI_FILE_OPEN,
                                                            .title = copy->open_wav,
                                                            .filter_name = "WAV",
                                                            .filter = "wav"},
                                    path, sizeof path))
                vr_play_wav(a->session, path);
        }
        cui_spacer(ui);
        if (live) {
            if (cui_button(ui, copy->record, .icon = CUI_ICON_CIRCLE, .variant = CUI_BUTTON_PRIMARY,
                           .size = CUI_SIZE_SM, .disabled = busy || count == 0))
                vr_start(a->session, a->source, a->device, 1);
            if (cui_button(ui, copy->monitor, .icon = CUI_ICON_MIC, .variant = CUI_BUTTON_GHOST,
                           .size = CUI_SIZE_SM, .disabled = busy || count == 0))
                vr_start(a->session, a->source, a->device, 0);
        } else if (cui_button(ui, copy->play, .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM,
                               .disabled = busy || count == 0))
            vr_play_recording(a->session, a->device);
        if (cui_button(ui, copy->stop, .variant = busy ? CUI_BUTTON_DANGER : CUI_BUTTON_GHOST,
                       .size = CUI_SIZE_SM, .disabled = !busy))
            vr_stop(a->session);
    }
    return count;
}

static void draw_playback_speed(cui_ctx *ui, app *a, const vr_copy *copy)
{
    const int count = bounded_count(vr_playback_preset_count(), MAX_SPEEDS);
    if (count <= 0)
        return;
    char labels[MAX_SPEEDS][24];
    const char *names[MAX_SPEEDS];
    const int previous = vr_playback_preset(a->session);
    int selected = previous >= 0 && previous < count ? previous : 0;
    for (int i = 0; i < count; ++i) {
        snprintf(labels[i], sizeof labels[i], "%.3g×", vr_playback_preset_value(i));
        names[i] = labels[i];
    }
    char speed_lbl[48];
    snprintf(speed_lbl, sizeof speed_lbl, "%s##speed", copy->playback_speed);
    cui_select(ui, speed_lbl, names, count, &selected, .width = CUI_PX(88));
    if (selected != previous && selected >= 0 && selected < count)
        vr_playback_set_preset(a->session, selected);
}

static void draw_statusbar(cui_ctx *ui, app *a, const vr_copy *copy)
{
    const unsigned long long dropped = (unsigned long long)a->levels.dropped;
    char drop_line[64];
    snprintf(drop_line, sizeof drop_line, "%llu %s", dropped, copy->dropped);
    cui_row(ui, .width = CUI_FILL, .gap = 12, .pad_y = 2) {
        cui_text(ui, drop_line, .size = 11.f,
                 .color = dropped > 0 ? CUI_COLOR_WARNING : CUI_COLOR_TEXT_SECONDARY);
        cui_textf(ui, "%s %.0f µs", copy->callback, a->levels.callback_us);
    }
    const char *saved = vr_saved_path(a->session);
    if (saved && *saved)
        cui_textf(ui, "%s %s", copy->saved, file_name(saved));
    const char *error = vr_error(a->session);
    if (error && *error)
        cui_text(ui, error, .color = CUI_COLOR_DANGER, .width = CUI_FILL, .size = 11.f);
}

static void frame(cui_ctx *ui, void *user)
{
    app *a = user;
    const vr_copy *copy = vr_copy_get(a->lang);
    bind_copy(a, copy);
    vr_read_levels(a->session, &a->levels);

    const int live = a->source != VR_SOURCE_RECORDING;
    const int active = analyzer_active(a);

    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .pad = 14, .gap = 8,
               .direction = copy->rtl ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
        draw_header(ui, a, copy);

        int refresh = 0;
        (void)draw_source_toolbar(ui, a, copy, &refresh);
        if (refresh) {
            if (live) {
                vr_refresh(a->session);
                a->device =
                    vr_settings_resolve_input_device(a->session, a->source, &a->settings);
            } else {
                vr_recordings_refresh(a->session);
                a->device = 0;
            }
        }

        cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 6, .min_height = 200, .pad = 8,
                   .radius = 6, .border = 1.f, .bg = CUI_COLOR_SURFACE) {
            int view = (int)a->analysis_ui.view;
            if (view < 0 || view >= ARRAY_COUNT(a->views))
                view = 0;
            cui_row(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8) {
                cui_segmented(ui, "View##analyzer", a->views, ARRAY_COUNT(a->views), &view,
                              .size = CUI_SIZE_SM);
                a->analysis_ui.view = (vr_view)view;
                vr_analysis_context_draw(ui, &a->analysis_ui, a->session, copy, &a->levels);
            }
            vr_analysis_ui_sync(&a->analysis_ui, a->session, active);
            vr_analysis_ui_input(ui, &a->analysis_ui, a->session, &a->levels, !live);
            vr_analysis_plot_draw(ui, &a->analysis_ui, a->session, copy, &a->levels, active);
        }

        vr_transport_draw(ui, &a->analysis_ui, a->session, copy, &a->levels, !live);
        if (!live) {
            cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
                draw_playback_speed(ui, a, copy);
            }
        }

        draw_statusbar(ui, a, copy);
    }

    if (busy_now(a))
        cui_request_wakeup(ui, 1.f / 30.f);

    if (!a->theme_synced) {
        cui_set_theme(ui, (cui_theme_mode)a->settings.theme);
        a->theme_synced = 1;
    }
    a->settings.theme = (int)cui_get_theme_mode(ui);

    vr_persisted_settings next;
    cui_window_placement wp;
    if (cui_app_placement(NULL, &wp))
        vr_settings_capture(&a->settings, &next, a->lang, a->source, a->device, &a->analysis_ui,
                            &a->chrome, a->session, &wp, cui_get_theme_mode(ui));
    else
        vr_settings_capture(&a->settings, &next, a->lang, a->source, a->device, &a->analysis_ui,
                            &a->chrome, a->session, NULL, cui_get_theme_mode(ui));
    if (memcmp(&a->settings, &next, sizeof next) != 0) {
        a->settings = next;
        vr_settings_save(&a->settings);
    }
}

int main(void)
{
    app a;
    memset(&a, 0, sizeof a);
    a.session = vr_open();
    if (!a.session)
        return 1;
    vr_analysis_ui_reset(&a.analysis_ui);
    vr_settings_load(&a.settings);

    cui_window_placement placement;
    memset(&placement, 0, sizeof placement);
    if (a.settings.has_window) {
        placement.x = a.settings.window_x;
        placement.y = a.settings.window_y;
        placement.width = a.settings.window_w;
        placement.height = a.settings.window_h;
        placement.state = (cui_window_state)a.settings.window_state;
        placement.has_position = true;
    }

    cui_app_desc desc = {.title = "Voice recorder",
                         .width = 1040,
                         .height = 840,
                         .min_width = 680,
                         .min_height = 720,
                         .theme = CUI_THEME_DARK,
                         .accent = CUI_ACCENT_NEUTRAL,
                         .placement = a.settings.has_window ? &placement : NULL};
    vr_settings_apply(&a.settings, &a.lang, &a.source, &a.device, &a.source_seen, &a.analysis_ui,
                      &a.chrome, a.session, &desc);
    a.settings.theme = desc.theme;

    for (int i = 0; i < bounded_count(vr_lang_count(), ARRAY_COUNT(a.lang_names)); ++i)
        a.lang_names[i] = vr_lang_name(i);

    cui_app *app = cui_app_create(&desc);
    if (!app)
        return 1;
    while (cui_app_frame(app))
        frame(cui_app_ui(app), &a);

    cui_window_placement final;
    if (cui_app_placement(app, &final))
        vr_settings_capture(NULL, &a.settings, a.lang, a.source, a.device, &a.analysis_ui,
                            &a.chrome, a.session, &final, (cui_theme_mode)a.settings.theme);
    vr_settings_save(&a.settings);

    cui_app_destroy(app);
    vr_close(a.session);
    return 0;
}