/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file app_ao.c
 * @brief Starts the frame task and runs SD jobs on the worker.
 */
#include "app_ao.h"

#include <stdatomic.h>
#include <string.h>

#include "gbc_audio.h"
#include "gbc_core.h"
#include "gbc_frame.h"
#include "gbc_rom.h"
#include "gbc_save.h"
#include "kode_worker.h"

/** @brief This file's log tag. */
#define TAG "gbc.ao"

/** @brief The worker's task name. */
#define APP_WORKER_NAME  "gbc_worker"

/** @brief The worker's stack, in PSRAM. The catalogue's floor is 8192. */
#define APP_WORKER_STACK_BYTES  8192U

/** @brief Jobs that may wait besides the one running. */
#define APP_WORKER_DEPTH  2U

/**
 * @brief The app's own signals. They start at MAX_SIG and are posted, never published.
 */
enum AppAoSignals {
    APP_JOB_DONE_SIG = MAX_SIG, /**< A worker job returned. */
    APP_REQ_SIG                 /**< The frame task wants a job. */
};

/**
 * @brief Posted request. Static, so the post does not allocate.
 */
typedef struct {
    QEvt           super; /**< QP/C event. */
    app_job_kind_t kind;  /**< The job. */
    uint8_t        slot;  /**< Savestate slot. */
} AppReqEvt;

/**
 * @brief The Active Object's own state, private to this file.
 */
typedef struct {
    QActive super;            /**< The QP/C base. Stays first. */
    kode_worker_t worker;     /**< File reads run here, off the Active Object's step. */
    uint16_t job_seq;         /**< The sequence number of the job this object waits for. */
    bool     job_busy;        /**< A job has been submitted and not answered. */
    bool     home_pending;    /**< HOME_SIG arrived; save, then reset. */
    uint8_t  home_tries;      /**< Defer retries. */
} AppAo;

/** @brief Its event queue. */
static QEvtPtr s_queue[KQP_AO_QUEUE_LEN];

/** @brief Its stack, in words. Internal RAM: an Active Object may write flash. */
static StackType_t s_stack[KQP_AO_STACK_BYTES / sizeof(StackType_t)];

/** @brief The one instance. */
static AppAo s_ao;

/** @brief Request events. Two, so a save can follow a scan. */
static AppReqEvt s_req[2];

/** @brief Next request slot. */
static uint8_t s_req_i = 0U;

/** @brief 1 while a job is in flight. */
static atomic_uint s_idle = 1U;

/** @brief Last job status. */
static atomic_uint s_status = 0U;

/** @brief Last job kind. */
static atomic_uint s_kind = 0U;

/** @brief Savestate buffer owned by the frame task. */
static uint8_t *s_state_buf = NULL;

/** @brief Bytes of s_state_buf. */
static uint32_t s_state_cap = 0U;

/** @brief Bytes to write, or bytes read. */
static uint32_t s_state_len = 0U;

/** @brief Slot for the state jobs. */
static uint8_t s_state_slot = 0U;

QActive * const AO_App = &s_ao.super;

static QState AppAo_initial(AppAo * const me, void const * const par);
static QState AppAo_running(AppAo * const me, QEvt const * const e);

/**
 * @brief Write cart RAM and the clock. Runs on the worker.
 */
static kode_status_t save_job(void *arg, uint32_t *value)
{
    uint32_t ram_len = 0U;
    uint8_t *ram = NULL;
    const char *name = NULL;
    int64_t clock = 0;
    kode_status_t rc = KODE_OK;

    (void)arg;
    if ( NULL == value )
    {
        return KODE_DENIED;
    }
    *value = 0U;
    name = gbc_rom_name();
    ram = gbc_core_cart_ram(&ram_len);
    clock = gbc_core_clock();
    if ( NULL == name )
    {
        return KODE_OK;
    }
    if ( !gbc_core_save_pending() && (NULL == ram) )
    {
        /* Still write the clock when one was supplied. */
    }
    rc = gbc_save_store(name, ram, ram_len, clock);
    if ( KODE_OK == rc )
    {
        gbc_core_save_clear();
        *value = ram_len;
    }
    return rc;
}

/**
 * @brief Write the savestate buffer. Runs on the worker.
 */
static kode_status_t state_save_job(void *arg, uint32_t *value)
{
    const char *name = gbc_rom_name();

    (void)arg;
    if ( NULL != value )
    {
        *value = 0U;
    }
    if ( (NULL == name) || (NULL == s_state_buf) || (0U == s_state_len) )
    {
        return KODE_DENIED;
    }
    if ( KODE_OK != gbc_state_store(name, s_state_slot, s_state_buf, s_state_len) )
    {
        return KODE_ERROR;
    }
    if ( NULL != value )
    {
        *value = s_state_len;
    }
    return KODE_OK;
}

/**
 * @brief Read a savestate into the buffer. Runs on the worker.
 */
static kode_status_t state_load_job(void *arg, uint32_t *value)
{
    const char *name = gbc_rom_name();
    uint32_t got = 0U;
    kode_status_t rc = KODE_DENIED;

    (void)arg;
    if ( NULL != value )
    {
        *value = 0U;
    }
    if ( (NULL == name) || (NULL == s_state_buf) )
    {
        return KODE_DENIED;
    }
    rc = gbc_state_load(name, s_state_slot, s_state_buf, s_state_cap, &got);
    s_state_len = got;
    if ( NULL != value )
    {
        *value = got;
    }
    return rc;
}

/**
 * @brief Submit one job to the worker.
 */
static bool submit_job(AppAo *me, app_job_kind_t kind, uint8_t slot)
{
    kode_worker_fn_t fn = NULL;
    kode_status_t rc = KODE_DENIED;

    s_state_slot = slot;
    switch ( kind )
    {
        case APP_JOB_SCAN:
        {
            fn = &gbc_rom_scan_job;
            break;
        }
        case APP_JOB_LOAD:
        {
            fn = &gbc_rom_load_job;
            break;
        }
        case APP_JOB_UNLOAD:
        {
            fn = &gbc_rom_unload_job;
            break;
        }
        case APP_JOB_SAVE:
        {
            fn = &save_job;
            break;
        }
        case APP_JOB_STATE_SAVE:
        {
            fn = &state_save_job;
            break;
        }
        case APP_JOB_STATE_LOAD:
        {
            fn = &state_load_job;
            break;
        }
        default:
        {
            break;
        }
    }
    if ( NULL == fn )
    {
        return false;
    }
    rc = kode_worker_submit(&me->worker, fn, NULL, (enum_t)APP_JOB_DONE_SIG, &me->job_seq);
    if ( KODE_OK != rc )
    {
        KLOG_W(TAG, "the worker took no job (status %d)", (int)rc);
        return false;
    }
    me->job_busy = true;
    atomic_store_explicit(&s_idle, 0U, memory_order_release);
    atomic_store_explicit(&s_kind, (unsigned)kind, memory_order_release);
    return true;
}

void AppAo_ctor(void)
{
    QActive_ctor(&s_ao.super, Q_STATE_CAST(&AppAo_initial));
}

void AppAo_request_save(void)
{
    AppAo_request_job(APP_JOB_SAVE, 0U);
}

void AppAo_request_job(app_job_kind_t kind, uint8_t slot)
{
    AppReqEvt *evt = &s_req[s_req_i];

    s_req_i ^= 1U;
    memset(evt, 0, sizeof(*evt));
    evt->super.sig = APP_REQ_SIG;
    evt->kind = kind;
    evt->slot = slot;
    atomic_store_explicit(&s_idle, 0U, memory_order_release);
    (void)QACTIVE_POST_X(AO_App, &evt->super, 1U, (void *)0);
}

bool AppAo_job_idle(void)
{
    return (0U != atomic_load_explicit(&s_idle, memory_order_acquire));
}

kode_status_t AppAo_job_status(void)
{
    return (kode_status_t)atomic_load_explicit(&s_status, memory_order_acquire);
}

app_job_kind_t AppAo_job_kind(void)
{
    return (app_job_kind_t)atomic_load_explicit(&s_kind, memory_order_acquire);
}

void AppAo_set_state_buf(uint8_t *buf, uint32_t cap)
{
    s_state_buf = buf;
    s_state_cap = cap;
}

uint32_t AppAo_state_bytes(void)
{
    return s_state_len;
}

void AppAo_set_state_bytes(uint32_t len)
{
    s_state_len = len;
}

void AppAo_start(void)
{
    QActive_setAttr(AO_App, TASK_NAME_ATTR, "gbc_ao");
    QACTIVE_START(AO_App, KODE_PRIO_USER_LOW, s_queue, Q_DIM(s_queue),
                  s_stack, sizeof(s_stack), (void *)0);
}

/**
 * @brief Subscribe, start the worker and the frame task, then ask for a scan.
 */
static QState AppAo_initial(AppAo * const me, void const * const par)
{
    kode_status_t rc;

    (void)par;
    QActive_subscribe(&me->super, HOME_SIG);
    rc = kode_worker_start(&me->worker, &me->super, APP_WORKER_NAME,
                           APP_WORKER_STACK_BYTES, (uint8_t)KODE_PRIO_USER_LOW,
                           (uint8_t)APP_WORKER_DEPTH);
    if ( KODE_OK != rc )
    {
        KLOG_E(TAG, "the worker did not start (status %d)", (int)rc);
    }
    else
    {
        (void)submit_job(me, APP_JOB_SCAN, 0U);
    }
    rc = kode_sys_audio_volume(GBC_AUDIO_VOLUME);
    if ( KODE_OK != rc )
    {
        KLOG_W(TAG, "volume %u was not taken (status %d)",
               (unsigned)GBC_AUDIO_VOLUME, (int)rc);
    }
    rc = kode_sys_audio_stream_open(&me->super);
    if ( KODE_OK != rc )
    {
        KLOG_W(TAG, "speaker stream was not asked (status %d)", (int)rc);
    }
    if ( !gbc_frame_start() )
    {
        KLOG_E(TAG, "no frame task");
    }
    KLOG_I(TAG, "up");
    return Q_TRAN(&AppAo_running);
}

/**
 * @brief Run jobs, answer HOME_SIG, and note the speaker stream.
 */
static QState AppAo_running(AppAo * const me, QEvt const * const e)
{
    QState status;

    switch ( e->sig )
    {
        case Q_ENTRY_SIG:
        {
            status = Q_HANDLED();
            break;
        }
        case APP_REQ_SIG:
        {
            AppReqEvt const * const req = Q_EVT_CAST(AppReqEvt);

            if ( !me->job_busy )
            {
                if ( !submit_job(me, req->kind, req->slot) )
                {
                    atomic_store_explicit(&s_idle, 1U, memory_order_release);
                }
            }
            status = Q_HANDLED();
            break;
        }
        case APP_JOB_DONE_SIG:
        {
            KqpWorkerDoneEvt const * const done = Q_EVT_CAST(KqpWorkerDoneEvt);

            if ( me->job_seq == done->seq )
            {
                me->job_busy = false;
                atomic_store_explicit(&s_status, (unsigned)done->status, memory_order_release);
                atomic_store_explicit(&s_idle, 1U, memory_order_release);
                if ( KODE_OK != done->status )
                {
                    KLOG_W(TAG, "job status %u", (unsigned)done->status);
                }
                if ( me->home_pending )
                {
                    app_job_kind_t const kind = AppAo_job_kind();

                    if ( (APP_JOB_SAVE != kind) && (NULL != gbc_rom_name()) )
                    {
                        (void)submit_job(me, APP_JOB_SAVE, 0U);
                    }
                    else
                    {
                        (void)kode_sys_home_now();
                    }
                }
            }
            status = Q_HANDLED();
            break;
        }
        case HOME_SIG:
        {
            kode_status_t rc = kode_sys_home_defer();

            me->home_pending = true;
            if ( KODE_OK != rc )
            {
                KLOG_W(TAG, "home defer status %d", (int)rc);
            }
            if ( !me->job_busy )
            {
                if ( NULL != gbc_rom_name() )
                {
                    (void)submit_job(me, APP_JOB_SAVE, 0U);
                }
                else
                {
                    (void)kode_sys_home_now();
                }
            }
            status = Q_HANDLED();
            break;
        }
        case AUDIO_STREAM_OPEN_RSP_SIG:
        {
            AudioDoneEvt const * const done = Q_EVT_CAST(AudioDoneEvt);

            gbc_audio_on_stream((kode_status_t)done->rc);
            if ( KODE_OK == (kode_status_t)done->rc )
            {
                KLOG_I(TAG, "volume %u, mute off; menu or console can change them",
                       (unsigned)GBC_AUDIO_VOLUME);
            }
            status = Q_HANDLED();
            break;
        }
        default:
        {
            status = Q_SUPER(&QHsm_top);
            break;
        }
    }
    return status;
}
