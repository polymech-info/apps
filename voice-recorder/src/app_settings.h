#ifndef VOICE_RECORDER_APP_SETTINGS_H
#define VOICE_RECORDER_APP_SETTINGS_H

#include "analysis_view.h"
#include "chrome.h"
#include "session.h"

#include <cui/cui_app.h>
#include <stdbool.h>

#define VR_SETTINGS_FILENAME "voice-recorder-settings.json"

#define VR_DEVICE_NAME_MAX 256

typedef struct vr_persisted_settings {
    int lang;
    int source;
    int device;
    char input_device_mic[VR_DEVICE_NAME_MAX];
    char input_device_loopback[VR_DEVICE_NAME_MAX];
    char output_device_name[VR_DEVICE_NAME_MAX];
    int view;
    int theme;
    int accent;
    int translucent;
    int playback_preset;
    int speakers;
    int loop_enabled;
    float loop_in;
    float loop_out;
    float freq_min;
    float freq_max;
    float db_min;
    float db_max;
    int harmonic_order;
    float wave_scale;
    float spectrum_smooth;
    int peak_hold;
    int window_w;
    int window_h;
    int window_x;
    int window_y;
    int window_state;
    int has_window;
    vr_analysis_limits limits;
    int limits_follow_plots;
    int output_device;
    int monitor_mode;
    float monitor_gain_db;
    int monitor_ab_filtered;
    int monitor_follow_limits;
} vr_persisted_settings;

void vr_settings_defaults(vr_persisted_settings *s);
bool vr_settings_load(vr_persisted_settings *s);
void vr_settings_save(const vr_persisted_settings *s);

int vr_settings_resolve_input_device(vr_session *session, int source,
                                       const vr_persisted_settings *s);

void vr_settings_apply(vr_persisted_settings *s, int *lang, int *source, int *device,
                       int *source_seen, vr_analysis_ui *analysis, pm_chrome *chrome,
                       vr_session *session, cui_app_desc *desc);

void vr_settings_capture(const vr_persisted_settings *prev, vr_persisted_settings *s, int lang,
                         int source, int device, const vr_analysis_ui *analysis,
                         const pm_chrome *chrome, vr_session *session,
                         const cui_window_placement *win, cui_theme_mode theme);

#endif