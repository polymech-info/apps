#pragma once

#include <stddef.h>
#include <stdint.h>

struct vr_session;

#ifdef __cplusplus
extern "C" {
#endif

void vr_session_ingest_pcm(vr_session* session, const int16_t* pcm, size_t frames);
void vr_session_playback_finished(vr_session* session);
void vr_session_on_playback_seek(vr_session* session, uint64_t first_sample);
float vr_session_playback_speed(const vr_session* session);

#ifdef __cplusplus
}
#endif