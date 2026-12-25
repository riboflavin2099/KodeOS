/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file app_ao.h
 * @brief The app's Active Object: it reacts to events and never blocks.
 */
#ifndef APP_AO_H_
#define APP_AO_H_

#include <stdbool.h>
#include <stdint.h>

#include "kode_sys.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Jobs the frame task asks for ---- */

/** @brief What the worker is doing, or last finished. */
typedef enum {
    APP_JOB_NONE = 0,    /**< Nothing submitted yet. */
    APP_JOB_SCAN,        /**< Page sd/gbc. */
    APP_JOB_LOAD,        /**< Load the name from gbc_rom_ask(). */
    APP_JOB_UNLOAD,      /**< Free the published ROM. */
    APP_JOB_SAVE,        /**< Write .sav and .rtc. */
    APP_JOB_STATE_SAVE,  /**< Write a savestate slot. */
    APP_JOB_STATE_LOAD   /**< Read a savestate slot. */
} app_job_kind_t;

/* ---- The Active Object ---- */

/** @brief The one instance, opaque outside app_ao.c. */
extern QActive * const AO_App;

/* ---- Calls ---- */

/**
 * @brief Construct the Active Object. Call after kode_init() and before AppAo_start().
 */
void AppAo_ctor(void);

/**
 * @brief Give the Active Object its task, queue and stack, and start it.
 */
void AppAo_start(void);

/**
 * @brief Ask the worker to write the battery save. Safe from the frame task.
 *
 * Dropped when the Active Object's queue is full.
 */
void AppAo_request_save(void);

/**
 * @brief Ask the worker to run one job. Safe from the frame task.
 *
 * Ignored while another job is in flight. The frame task polls AppAo_job_idle().
 *
 * @param kind The job.
 * @param slot Savestate slot for STATE_SAVE and STATE_LOAD. Ignored otherwise.
 */
void AppAo_request_job(app_job_kind_t kind, uint8_t slot);

/**
 * @brief Whether the worker has finished the last job.
 * @return true when a new request will be taken.
 */
bool AppAo_job_idle(void);

/**
 * @brief Status of the last finished job.
 * @return The worker status, or KODE_OK when none has finished.
 */
kode_status_t AppAo_job_status(void);

/**
 * @brief Kind of the last finished job.
 * @return The kind.
 */
app_job_kind_t AppAo_job_kind(void);

/**
 * @brief Point the savestate jobs at the frame task's PSRAM buffer.
 * @param buf Buffer. Stays for the life of the app.
 * @param cap Bytes of buf.
 */
void AppAo_set_state_buf(uint8_t *buf, uint32_t cap);

/**
 * @brief Bytes the last STATE_LOAD read, or STATE_SAVE wrote.
 * @return The count.
 */
uint32_t AppAo_state_bytes(void);

/**
 * @brief Remember how many bytes STATE_SAVE should write.
 * @param len Bytes at the start of the state buffer.
 */
void AppAo_set_state_bytes(uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* APP_AO_H_ */
