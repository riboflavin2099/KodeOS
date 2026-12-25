/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gbc_audio.c
 * @brief Feed the app AO's codec stream. The frame task is the one writer.
 *
 * kode_sys_audio_stream_open() is the app AO's call. This file only writes
 * after that open has been answered KODE_OK. The C5, which enables the
 * speaker amplifier, is reset and left running because this app links
 * AO_Audio and does not link AO_Radio. The first part of a second can be
 * quiet while that boot finishes.
 */
#include "gbc_audio.h"

#include "app_ao.h"
#include "kode_log.h"
#include "kode_sys.h"

/** @brief This file's log tag. */
#define TAG "gbc.audio"

/** @brief True once AUDIO_STREAM_OPEN_RSP_SIG said the ring is playing. */
static bool s_open = false;

/** @brief So the closed-stream line is logged once. */
static bool s_said_closed = false;

/** @brief Frames that did not reach the ring. */
static uint32_t s_dropped = 0U;

kode_status_t gbc_audio_open(void)
{
    KLOG_I(TAG, "speaker stream requested, %u Hz mono, volume %u",
           (unsigned)GBC_AUDIO_RATE_HZ, (unsigned)GBC_AUDIO_VOLUME);
    return KODE_OK;
}

void gbc_audio_on_stream(kode_status_t rc)
{
    if ( KODE_OK == rc )
    {
        s_open = true;
        s_said_closed = false;
        KLOG_I(TAG, "speaker stream open");
    }
    else
    {
        s_open = false;
        KLOG_W(TAG, "speaker stream refused, status %u", (unsigned)rc);
    }
}

void gbc_audio_write(const int16_t *frames, size_t n)
{
    size_t taken = 0U;
    kode_status_t rc = KODE_DENIED;

    if ( (NULL == frames) || (0U == n) )
    {
        return;
    }
    if ( !s_open )
    {
        s_dropped += (uint32_t)n;
        if ( !s_said_closed )
        {
            KLOG_I(TAG, "speaker stream not open yet; frames dropped until it is");
            s_said_closed = true;
        }
        return;
    }
    rc = kode_sys_audio_stream_write(AO_App, frames, n,
                                     KODE_SYS_AUDIO_CHANNELS_MONO, &taken);
    if ( taken > n )
    {
        taken = n;
    }
    if ( taken < n )
    {
        s_dropped += (uint32_t)(n - taken);
    }
    if ( KODE_DENIED == rc )
    {
        s_open = false;
        KLOG_W(TAG, "speaker stream write refused; later frames dropped");
    }
}

uint32_t gbc_audio_dropped(void)
{
    return s_dropped;
}
