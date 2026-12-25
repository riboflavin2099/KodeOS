/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gbc_audio.h
 * @brief 48 kHz mono into the codec stream AO_Audio owns.
 */
#ifndef GBC_AUDIO_H_
#define GBC_AUDIO_H_

#include <stddef.h>
#include <stdint.h>

#include "kode_defs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- The rate the codec actually runs at ---- */

/**
 * @brief Samples per second the ES8311 plays.
 *
 * minigb_apu runs at 32768 Hz stereo. gbc_mix.c resamples to this rate,
 * mono, before gbc_audio_write().
 */
#define GBC_AUDIO_RATE_HZ  48000U

/**
 * @brief Output volume asked at startup, 0 to 100.
 *
 * 100 is the speaker's cap on this board. The console verb `audio` can
 * change `vol` and `out_mute` while the app runs.
 */
#define GBC_AUDIO_VOLUME  80U

/* ---- Calls ---- */

/**
 * @brief Note that the frame task is up. The stream itself is opened by the app AO.
 *
 * @return KODE_OK. Playback waits until gbc_audio_on_stream() is told KODE_OK.
 */
kode_status_t gbc_audio_open(void);

/**
 * @brief The app AO's answer to opening the stream.
 *
 * @param rc What AUDIO_STREAM_OPEN_RSP_SIG carried.
 */
void gbc_audio_on_stream(kode_status_t rc);

/**
 * @brief Queue mono frames on the open stream.
 *
 * Before the stream is open, or when the ring cannot take them, the frames
 * are dropped and counted. The call does not wait.
 *
 * @param frames  48 kHz mono s16. Ignored when n is 0.
 * @param n       How many frames.
 */
void gbc_audio_write(const int16_t *frames, size_t n);

/**
 * @brief Frames dropped because the stream was closed or the ring was full.
 * @return The count since boot.
 */
uint32_t gbc_audio_dropped(void);

#ifdef __cplusplus
}
#endif

#endif /* GBC_AUDIO_H_ */
