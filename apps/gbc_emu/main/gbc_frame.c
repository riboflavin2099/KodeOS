/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gbc_frame.c
 * @brief Picker, gameplay and the in-game menu, on the core the Active Objects are not pinned to.
 */
#include "gbc_frame.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_timer.h"
#include "app_ao.h"
#include "gbc_audio.h"
#include "gbc_core.h"
#include "gbc_display.h"
#include "gbc_input.h"
#include "gbc_list.h"
#include "gbc_menu.h"
#include "gbc_rom.h"
#include "kode.h"
#include "kode_log.h"
#include "kode_sys.h"
#include "kqp_config.h"

/** @brief This file's log tag. */
#define TAG "gbc.frame"

/** @brief Stack of the frame task, in bytes. ESP-IDF's xTaskCreate counts bytes.
 *  Walnut's line renderer keeps a scanline on this stack, so it is larger
 *  than the Active Object's. The allocation is internal RAM, not a static. */
#define GBC_FRAME_STACK_BYTES  24576U

/** @brief How often the task says it is still presenting, in frames. */
#define GBC_LOG_EVERY  120U

/** @brief How often a battery write is requested, in guest frames. */
#define GBC_SAVE_EVERY  300U

/** @brief Pause when the panel is not ready, so the task does not spin. */
#define GBC_RETRY_MS  20U

/** @brief Savestate buffer. Header, gb_s, APU and 128 KiB of cart RAM fit. */
#define GBC_STATE_BUF  (256U * 1024U)

/**
 * @brief What the frame task is showing.
 */
typedef enum {
    UI_SCAN = 0,   /**< Waiting for the directory scan. */
    UI_PICKER,     /**< ROM list. */
    UI_LOADING,    /**< Waiting for a ROM load. */
    UI_PLAY,       /**< Guest running. */
    UI_MENU,       /**< Guest paused, menu overlay. */
    UI_STATE_SAVE, /**< Waiting for a savestate write. */
    UI_STATE_LOAD, /**< Waiting for a savestate read. */
    UI_LEAVE,      /**< Saving, then unloading, then the picker. */
    UI_HOME        /**< Saving, then kodeOS. */
} ui_mode_t;

/**
 * @brief Edge detector for one control.
 */
typedef struct {
    bool up;
    bool down;
    bool left;
    bool right;
    bool a;
    bool b;
    bool finger;
    bool menu;
} ui_edge_t;

/**
 * @brief True on the frame a level goes from up to down.
 */
static bool rose(bool now, bool *was)
{
    bool const hit = now && !*was;

    *was = now;
    return hit;
}

/**
 * @brief Apply volume and mute from the menu.
 */
static void apply_audio(const gbc_menu_t *menu)
{
    (void)kode_sys_audio_volume(menu->volume);
    (void)kode_sys_audio_mute(menu->mute);
}

/**
 * @brief Which picker row a tap landed on, or -1.
 */
static int picker_hit(const gbc_picker_t *picker, int16_t y)
{
    int row = -1;

    if ( (int16_t)GBC_PICKER_LIST_Y <= y )
    {
        int const vis = ((int)y - GBC_PICKER_LIST_Y) / GBC_UI_ROW_H;

        if ( (0 <= vis) && ((int)GBC_PICKER_ROWS > vis) )
        {
            uint32_t const idx = picker->scroll + (uint32_t)vis;

            if ( idx < gbc_picker_rows(picker) )
            {
                row = (int)idx;
            }
        }
    }
    return row;
}

/**
 * @brief Which menu row a tap landed on, or -1.
 */
static int menu_hit(const gbc_menu_t *menu, int16_t y)
{
    int row = -1;

    if ( (int16_t)GBC_MENU_LIST_Y <= y )
    {
        int const vis = ((int)y - GBC_MENU_LIST_Y) / GBC_UI_ROW_H;

        if ( (0 <= vis) && ((int)gbc_menu_rows(menu) > vis) )
        {
            row = vis;
        }
    }
    return row;
}

/**
 * @brief Start a battery save, then remember the next mode.
 */
static void begin_leave(ui_mode_t *mode, ui_mode_t next)
{
    if ( gbc_core_running() )
    {
        AppAo_request_job(APP_JOB_SAVE, 0U);
        *mode = next;
    }
    else if ( UI_HOME == next )
    {
        kode_exit();
    }
    else
    {
        AppAo_request_job(APP_JOB_SCAN, 0U);
        *mode = UI_SCAN;
    }
}

/**
 * @brief The frame loop.
 * @param arg Unused.
 */
static void frame_task(void *arg)
{
    uint16_t *lcd = heap_caps_malloc(GBC_LCD_PIXELS * sizeof(uint16_t),
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *state = heap_caps_malloc(GBC_STATE_BUF, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint32_t frames = 0U;
    uint32_t dropped = 0U;
    ui_mode_t mode = UI_SCAN;
    gbc_picker_t picker;
    gbc_menu_t menu;
    ui_edge_t was;
    const char *status = "SCANNING SD/GBC";

    (void)arg;
    (void)gbc_audio_open();
    gbc_picker_reset(&picker);
    gbc_menu_reset(&menu);
    memset(&was, 0, sizeof(was));
    if ( NULL != state )
    {
        AppAo_set_state_buf(state, GBC_STATE_BUF);
    }
    if ( NULL == lcd )
    {
        KLOG_E(TAG, "no PSRAM for the %u byte LCD frame",
               (unsigned)(GBC_LCD_PIXELS * sizeof(uint16_t)));
    }
    else
    {
        unsigned lcd_psram = 0U;

        if ( esp_ptr_external_ram(lcd) )
        {
            lcd_psram = 1U;
        }
        KLOG_I(TAG, "lcd buffer %u bytes, psram %u",
               (unsigned)(GBC_LCD_PIXELS * sizeof(uint16_t)), lcd_psram);
        KLOG_I(TAG, "picker on launch; tap the top bar for the in-game menu");
    }
    while ( NULL != lcd )
    {
        gbc_pad_t pad;
        uint32_t rom_len = 0U;
        const uint8_t *rom = NULL;
        int64_t const t0 = esp_timer_get_time();
        gbc_core_stats_t stats;
        uint32_t loop_us = 0U;
        unsigned lcd_psram = 0U;
        unsigned gb_psram = 0U;
        unsigned rom_psram = 0U;
        unsigned ram_psram = 0U;

        gbc_input_read(&pad);
        {
            bool const e_up = rose(pad.up, &was.up);
            bool const e_down = rose(pad.down, &was.down);
            bool const e_left = rose(pad.left, &was.left);
            bool const e_right = rose(pad.right, &was.right);
            bool const e_a = rose(pad.a, &was.a);
            bool const e_b = rose(pad.b, &was.b);
            bool const e_finger = rose(pad.finger, &was.finger);
            bool const e_menu = rose(pad.menu, &was.menu);

            rom = gbc_rom_data(&rom_len);

            if ( UI_SCAN == mode )
            {
                if ( AppAo_job_idle() && gbc_rom_scanned()
                    && (APP_JOB_SCAN == AppAo_job_kind()) )
                {
                    gbc_rom_catalog(&picker);
                    mode = UI_PICKER;
                    if ( (NULL != status) && (0 == strcmp(status, "SCANNING SD/GBC")) )
                    {
                        status = NULL;
                    }
                }
                (void)gbc_display_present_picker(&picker, "SCANNING SD/GBC");
            }
            else if ( UI_PICKER == mode )
            {
                if ( e_up || e_left )
                {
                    gbc_picker_move(&picker, -1);
                }
                if ( e_down || e_right )
                {
                    gbc_picker_move(&picker, 1);
                }
                if ( e_finger )
                {
                    int const hit = picker_hit(&picker, pad.ty);

                    if ( 0 <= hit )
                    {
                        picker.cursor = (uint32_t)hit;
                    }
                }
                if ( e_b || (e_a && gbc_picker_on_exit(&picker))
                    || (e_finger && gbc_picker_on_exit(&picker)
                        && (picker_hit(&picker, pad.ty) == (int)picker.cursor)) )
                {
                    begin_leave(&mode, UI_HOME);
                }
                else if ( e_a || (e_finger && !gbc_picker_on_exit(&picker)
                                 && (picker_hit(&picker, pad.ty) >= 0)) )
                {
                    const gbc_rom_ent_t *sel = gbc_picker_selected(&picker);

                    if ( NULL != sel )
                    {
                        gbc_rom_ask(sel->name);
                        AppAo_request_job(APP_JOB_LOAD, 0U);
                        mode = UI_LOADING;
                    }
                }
                (void)gbc_display_present_picker(&picker, status);
            }
            else if ( UI_LOADING == mode )
            {
                if ( AppAo_job_idle() && (APP_JOB_LOAD == AppAo_job_kind()) )
                {
                    if ( (KODE_OK == AppAo_job_status()) && (NULL != gbc_rom_data(NULL)) )
                    {
                        uint8_t *ram = NULL;
                        uint32_t ram_len = 0U;

                        gbc_menu_reset(&menu);
                        gbc_core_set_speed(1U);
                        apply_audio(&menu);
                        ram = gbc_rom_ram(&ram_len);
                        (void)gbc_core_open(gbc_rom_data(&rom_len), rom_len, ram, ram_len);
                        mode = UI_PLAY;
                    }
                    else
                    {
                        status = "LOAD FAILED";
                        AppAo_request_job(APP_JOB_SCAN, 0U);
                        mode = UI_SCAN;
                    }
                }
                (void)gbc_display_present_picker(&picker, "LOADING");
            }
            else if ( UI_PLAY == mode )
            {
                if ( e_menu )
                {
                    gbc_menu_open(&menu);
                    mode = UI_MENU;
                    (void)gbc_display_present_menu(lcd, &menu);
                }
                else
                {
                    gbc_core_set_speed(menu.speed);
                    gbc_core_draw(lcd, &pad, rom, rom_len);
                    if ( !gbc_display_present(lcd, &pad) )
                    {
                        dropped++;
                        vTaskDelay(pdMS_TO_TICKS(GBC_RETRY_MS));
                    }
                    if ( (0U == (gbc_core_frames() % GBC_SAVE_EVERY))
                        && gbc_core_save_pending() && AppAo_job_idle() )
                    {
                        AppAo_request_save();
                    }
                }
            }
            else if ( UI_MENU == mode )
            {
                gbc_menu_act_t act = GBC_MENU_ACT_NONE;

                if ( e_up )
                {
                    gbc_menu_move(&menu, -1);
                }
                if ( e_down )
                {
                    gbc_menu_move(&menu, 1);
                }
                if ( e_finger )
                {
                    int const hit = menu_hit(&menu, pad.ty);

                    if ( 0 <= hit )
                    {
                        menu.cursor = (uint32_t)hit;
                        act = gbc_menu_activate(&menu);
                    }
                }
                if ( e_a )
                {
                    act = gbc_menu_activate(&menu);
                }
                if ( e_b || e_menu )
                {
                    act = gbc_menu_back(&menu);
                }
                if ( GBC_MENU_ACT_RESUME == act )
                {
                    mode = UI_PLAY;
                }
                else if ( GBC_MENU_ACT_AUDIO == act )
                {
                    apply_audio(&menu);
                }
                else if ( GBC_MENU_ACT_SAVE == act )
                {
                    uint32_t wrote = 0U;

                    if ( (NULL != state)
                        && gbc_core_state_save(state, GBC_STATE_BUF, &wrote) )
                    {
                        AppAo_set_state_bytes(wrote);
                        AppAo_request_job(APP_JOB_STATE_SAVE, menu.slot);
                        mode = UI_STATE_SAVE;
                    }
                }
                else if ( GBC_MENU_ACT_LOAD == act )
                {
                    AppAo_request_job(APP_JOB_STATE_LOAD, menu.slot);
                    mode = UI_STATE_LOAD;
                }
                else if ( GBC_MENU_ACT_EXIT == act )
                {
                    gbc_menu_close(&menu);
                    begin_leave(&mode, UI_LEAVE);
                }
                if ( UI_MENU == mode )
                {
                    (void)gbc_display_present_menu(lcd, &menu);
                }
                else if ( UI_PLAY == mode )
                {
                    (void)gbc_display_present(lcd, &pad);
                }
                else
                {
                    (void)gbc_display_present_picker(&picker, "SAVING");
                }
            }
            else if ( UI_STATE_SAVE == mode )
            {
                if ( AppAo_job_idle() && (APP_JOB_STATE_SAVE == AppAo_job_kind()) )
                {
                    mode = UI_MENU;
                }
                (void)gbc_display_present_menu(lcd, &menu);
            }
            else if ( UI_STATE_LOAD == mode )
            {
                if ( AppAo_job_idle() && (APP_JOB_STATE_LOAD == AppAo_job_kind()) )
                {
                    if ( KODE_OK == AppAo_job_status() )
                    {
                        (void)gbc_core_state_load(state, AppAo_state_bytes());
                        gbc_core_draw(lcd, NULL, rom, rom_len);
                    }
                    mode = UI_MENU;
                }
                (void)gbc_display_present_menu(lcd, &menu);
            }
            else if ( (UI_LEAVE == mode) || (UI_HOME == mode) )
            {
                if ( AppAo_job_idle() )
                {
                    app_job_kind_t const kind = AppAo_job_kind();

                    if ( APP_JOB_SAVE == kind )
                    {
                        gbc_core_close();
                        AppAo_request_job(APP_JOB_UNLOAD, 0U);
                    }
                    else if ( APP_JOB_UNLOAD == kind )
                    {
                        if ( UI_HOME == mode )
                        {
                            kode_exit();
                        }
                        else
                        {
                            AppAo_request_job(APP_JOB_SCAN, 0U);
                            mode = UI_SCAN;
                        }
                    }
                    else if ( (APP_JOB_SCAN == kind) && (UI_LEAVE == mode) )
                    {
                        gbc_rom_catalog(&picker);
                        mode = UI_PICKER;
                    }
                }
                (void)gbc_display_present_picker(&picker, "SAVING");
            }
        }
        loop_us = (uint32_t)(esp_timer_get_time() - t0);
        frames++;
        if ( 0U == (frames % GBC_LOG_EVERY) )
        {
            gbc_core_stats(&stats);
            if ( esp_ptr_external_ram(lcd) )
            {
                lcd_psram = 1U;
            }
            if ( stats.gb_external )
            {
                gb_psram = 1U;
            }
            if ( stats.rom_external )
            {
                rom_psram = 1U;
            }
            if ( stats.ram_external )
            {
                ram_psram = 1U;
            }
            KLOG_I(TAG,
                   "emu last %u us avg %u us worst %u us loop %u us drops %u frames %u audio %u speaker_drop %u psram lcd %u gb %u rom %u ram %u",
                   (unsigned)stats.last_us, (unsigned)stats.avg_us,
                   (unsigned)stats.worst_us, (unsigned)loop_us,
                   (unsigned)dropped, (unsigned)frames,
                   (unsigned)stats.audio_frames,
                   (unsigned)gbc_audio_dropped(),
                   lcd_psram, gb_psram, rom_psram, ram_psram);
        }
    }
    while ( true )
    {
        vTaskDelay(pdMS_TO_TICKS(1000U));
    }
}

bool gbc_frame_start(void)
{
    BaseType_t const ok = xTaskCreatePinnedToCore(frame_task, "gbc_frame",
                                                  GBC_FRAME_STACK_BYTES, NULL,
                                                  (UBaseType_t)KODE_PRIO_USER_GUI,
                                                  NULL, 1);
    bool started = false;

    if ( pdPASS == ok )
    {
        started = true;
        KLOG_I(TAG, "frame task on core 1");
    }
    else
    {
        KLOG_E(TAG, "frame task did not start");
    }
    return started;
}
