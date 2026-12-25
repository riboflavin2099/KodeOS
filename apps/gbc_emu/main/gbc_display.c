/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gbc_display.c
 * @brief 2x nearest-neighbour blit into the panel back buffer.
 *
 * kdrv_display.h is the LCD driver header. Rule C3 of the catalogue warns
 * on that include. The frame task is the renderer for this app, the same
 * arrangement Kody Kart uses, because a widget screen cannot present a
 * frame every panel refresh.
 */
#include "gbc_display.h"

#include <stdio.h>
#include <string.h>

#include "kdrv_display.h"
#include "kode_log.h"

/** @brief This file's log tag. */
#define TAG "gbc.display"

/** @brief How long to wait for the previous flip before skipping a frame. */
#define GBC_FLUSH_WAIT_MS  30U

/** @brief Left edge of the 2x picture. (410 - 320) / 2. */
#define GBC_VIEW_X  (((uint32_t)KBSP_LCD_H_RES - (GBC_LCD_W * GBC_LCD_SCALE)) / 2U)

/** @brief True after a flush that the next present must wait out. */
static bool s_flip_busy = false;

/** @brief True once a missing back buffer has been logged. */
static bool s_said_down = false;

/**
 * @brief Pack an 8-bit channel colour into RGB565.
 * @param r Red, 0..255.
 * @param g Green, 0..255.
 * @param b Blue, 0..255.
 * @return The pixel.
 */
static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((uint16_t)(r >> 3) << 11)
                      | ((uint16_t)(g >> 2) << 5)
                      | (uint16_t)(b >> 3));
}

/**
 * @brief Fill one axis-aligned rectangle of the panel buffer.
 * @param fb  The back buffer, stride KBSP_LCD_H_RES.
 * @param x   Left.
 * @param y   Top.
 * @param w   Width.
 * @param h   Height.
 * @param rgb The colour.
 */
static void fill_rect(uint16_t *fb, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                      uint16_t rgb)
{
    uint32_t row = 0U;

    for ( row = 0U; h > row; row++ )
    {
        uint32_t col = 0U;
        uint16_t *dst = &fb[(((y + row) * (uint32_t)KBSP_LCD_H_RES) + x)];

        for ( col = 0U; w > col; col++ )
        {
            dst[col] = rgb;
        }
    }
}

/**
 * @brief Copy the Game Boy frame at 2x into the panel buffer.
 * @param fb   The back buffer.
 * @param lcd  160x144 RGB565.
 */
static void blit_2x(uint16_t *fb, const uint16_t *lcd)
{
    uint32_t y = 0U;

    for ( y = 0U; GBC_LCD_H > y; y++ )
    {
        uint32_t x = 0U;
        uint32_t const dy = GBC_VIEW_Y + (y * GBC_LCD_SCALE);

        for ( x = 0U; GBC_LCD_W > x; x++ )
        {
            uint16_t const px = lcd[(y * GBC_LCD_W) + x];
            uint32_t const dx = GBC_VIEW_X + (x * GBC_LCD_SCALE);
            uint32_t const stride = (uint32_t)KBSP_LCD_H_RES;

            fb[(dy * stride) + dx] = px;
            fb[(dy * stride) + dx + 1U] = px;
            fb[((dy + 1U) * stride) + dx] = px;
            fb[((dy + 1U) * stride) + dx + 1U] = px;
        }
    }
}

/**
 * @brief Wait out the previous flip and take the back buffer.
 * @param fb Receives the buffer.
 * @return true when fb is ready to paint.
 */
static bool acquire_fb(uint16_t **fb)
{
    void *back = NULL;
    bool ready = true;

    if ( s_flip_busy )
    {
        ready = kdrv_display_flush_wait(GBC_FLUSH_WAIT_MS);
        if ( ready )
        {
            s_flip_busy = false;
        }
    }
    if ( ready )
    {
        back = kdrv_display_back_buffer();
        if ( NULL == back )
        {
            ready = false;
            if ( !s_said_down )
            {
                KLOG_I(TAG, "panel back buffer not up yet");
                s_said_down = true;
            }
        }
    }
    if ( ready )
    {
        *fb = (uint16_t *)back;
    }
    return ready;
}

/**
 * @brief Flush the whole panel.
 * @param fb The back buffer.
 * @return true when the frame was queued.
 */
static bool flush_fb(uint16_t *fb)
{
    kode_status_t const st = kdrv_display_flush(0, 0, (int32_t)KBSP_LCD_H_RES,
                                                (int32_t)KBSP_LCD_V_RES, fb, true);
    bool queued = false;

    if ( KODE_OK == st )
    {
        s_flip_busy = true;
        s_said_down = false;
        queued = true;
    }
    return queued;
}

/**
 * @brief Paint every pixel black.
 * @param fb The back buffer.
 */
static void clear_fb(uint16_t *fb)
{
    uint32_t i = 0U;
    uint32_t const n = (uint32_t)KBSP_LCD_H_RES * (uint32_t)KBSP_LCD_V_RES;

    for ( i = 0U; n > i; i++ )
    {
        fb[i] = 0U;
    }
}

/*
 * 5x7 glyphs for ASCII 32..90. Lower case is drawn as upper case. Each
 * glyph is five columns, bit 0 at the top.
 */
static const uint8_t s_font[59][5] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00 }, /*   */
    { 0x00, 0x00, 0x5F, 0x00, 0x00 }, /* ! */
    { 0x00, 0x07, 0x00, 0x07, 0x00 }, /* " */
    { 0x14, 0x7F, 0x14, 0x7F, 0x14 }, /* # */
    { 0x24, 0x2A, 0x7F, 0x2A, 0x12 }, /* $ */
    { 0x23, 0x13, 0x08, 0x64, 0x62 }, /* % */
    { 0x36, 0x49, 0x55, 0x22, 0x50 }, /* & */
    { 0x00, 0x05, 0x03, 0x00, 0x00 }, /* ' */
    { 0x00, 0x1C, 0x22, 0x41, 0x00 }, /* ( */
    { 0x00, 0x41, 0x22, 0x1C, 0x00 }, /* ) */
    { 0x08, 0x2A, 0x1C, 0x2A, 0x08 }, /* * */
    { 0x08, 0x08, 0x3E, 0x08, 0x08 }, /* + */
    { 0x00, 0x50, 0x30, 0x00, 0x00 }, /* , */
    { 0x08, 0x08, 0x08, 0x08, 0x08 }, /* - */
    { 0x00, 0x60, 0x60, 0x00, 0x00 }, /* . */
    { 0x20, 0x10, 0x08, 0x04, 0x02 }, /* / */
    { 0x3E, 0x51, 0x49, 0x45, 0x3E }, /* 0 */
    { 0x00, 0x42, 0x7F, 0x40, 0x00 }, /* 1 */
    { 0x42, 0x61, 0x51, 0x49, 0x46 }, /* 2 */
    { 0x21, 0x41, 0x45, 0x4B, 0x31 }, /* 3 */
    { 0x18, 0x14, 0x12, 0x7F, 0x10 }, /* 4 */
    { 0x27, 0x45, 0x45, 0x45, 0x39 }, /* 5 */
    { 0x3C, 0x4A, 0x49, 0x49, 0x30 }, /* 6 */
    { 0x01, 0x71, 0x09, 0x05, 0x03 }, /* 7 */
    { 0x36, 0x49, 0x49, 0x49, 0x36 }, /* 8 */
    { 0x06, 0x49, 0x49, 0x29, 0x1E }, /* 9 */
    { 0x00, 0x36, 0x36, 0x00, 0x00 }, /* : */
    { 0x00, 0x56, 0x36, 0x00, 0x00 }, /* ; */
    { 0x00, 0x08, 0x14, 0x22, 0x41 }, /* < */
    { 0x14, 0x14, 0x14, 0x14, 0x14 }, /* = */
    { 0x41, 0x22, 0x14, 0x08, 0x00 }, /* > */
    { 0x02, 0x01, 0x51, 0x09, 0x06 }, /* ? */
    { 0x32, 0x49, 0x79, 0x41, 0x3E }, /* @ */
    { 0x7E, 0x11, 0x11, 0x11, 0x7E }, /* A */
    { 0x7F, 0x49, 0x49, 0x49, 0x36 }, /* B */
    { 0x3E, 0x41, 0x41, 0x41, 0x22 }, /* C */
    { 0x7F, 0x41, 0x41, 0x22, 0x1C }, /* D */
    { 0x7F, 0x49, 0x49, 0x49, 0x41 }, /* E */
    { 0x7F, 0x09, 0x09, 0x01, 0x01 }, /* F */
    { 0x3E, 0x41, 0x41, 0x51, 0x32 }, /* G */
    { 0x7F, 0x08, 0x08, 0x08, 0x7F }, /* H */
    { 0x00, 0x41, 0x7F, 0x41, 0x00 }, /* I */
    { 0x20, 0x40, 0x41, 0x3F, 0x01 }, /* J */
    { 0x7F, 0x08, 0x14, 0x22, 0x41 }, /* K */
    { 0x7F, 0x40, 0x40, 0x40, 0x40 }, /* L */
    { 0x7F, 0x02, 0x04, 0x02, 0x7F }, /* M */
    { 0x7F, 0x04, 0x08, 0x10, 0x7F }, /* N */
    { 0x3E, 0x41, 0x41, 0x41, 0x3E }, /* O */
    { 0x7F, 0x09, 0x09, 0x09, 0x06 }, /* P */
    { 0x3E, 0x41, 0x51, 0x21, 0x5E }, /* Q */
    { 0x7F, 0x09, 0x19, 0x29, 0x46 }, /* R */
    { 0x46, 0x49, 0x49, 0x49, 0x31 }, /* S */
    { 0x01, 0x01, 0x7F, 0x01, 0x01 }, /* T */
    { 0x3F, 0x40, 0x40, 0x40, 0x3F }, /* U */
    { 0x1F, 0x20, 0x40, 0x20, 0x1F }, /* V */
    { 0x7F, 0x20, 0x18, 0x20, 0x7F }, /* W */
    { 0x63, 0x14, 0x08, 0x14, 0x63 }, /* X */
    { 0x03, 0x04, 0x78, 0x04, 0x03 }, /* Y */
    { 0x61, 0x51, 0x49, 0x45, 0x43 }  /* Z */
};

/**
 * @brief Draw one glyph at 2x.
 */
static void draw_glyph(uint16_t *fb, uint32_t x, uint32_t y, char ch, uint16_t rgb)
{
    uint8_t idx = 0U;
    uint32_t col = 0U;

    if ( ('a' <= ch) && ('z' >= ch) )
    {
        ch = (char)(ch - ('a' - 'A'));
    }
    if ( (32 > (unsigned char)ch) || (90 < (unsigned char)ch) )
    {
        ch = '?';
    }
    idx = (uint8_t)((unsigned char)ch - 32U);
    for ( col = 0U; 5U > col; col++ )
    {
        uint8_t bits = s_font[idx][col];
        uint32_t row = 0U;

        for ( row = 0U; 7U > row; row++ )
        {
            if ( 0U != (bits & (uint8_t)(1U << row)) )
            {
                fill_rect(fb, x + (col * 2U), y + (row * 2U), 2U, 2U, rgb);
            }
        }
    }
}

/**
 * @brief Draw a string at 2x. Stops at the right edge.
 */
static void draw_text(uint16_t *fb, uint32_t x, uint32_t y, const char *text, uint16_t rgb)
{
    uint32_t cx = x;

    if ( NULL == text )
    {
        return;
    }
    while ( ('\0' != *text) && ((cx + 12U) < (uint32_t)KBSP_LCD_H_RES) )
    {
        draw_glyph(fb, cx, y, *text, rgb);
        cx += 12U;
        text++;
    }
}

/**
 * @brief Format a file size as 12K or 1.0M.
 */
static void size_text(uint32_t size, char *out, uint32_t cap)
{
    if ( (1024U * 1024U) <= size )
    {
        (void)snprintf(out, cap, "%uM", (unsigned)((size + (512U * 1024U)) / (1024U * 1024U)));
    }
    else if ( 1024U <= size )
    {
        (void)snprintf(out, cap, "%uK", (unsigned)((size + 512U) / 1024U));
    }
    else
    {
        (void)snprintf(out, cap, "%uB", (unsigned)size);
    }
}

bool gbc_display_present(const uint16_t *lcd, const gbc_pad_t *pad)
{
    uint16_t *fb = NULL;
    bool queued = false;

    if ( (NULL != lcd) && acquire_fb(&fb) )
    {
        uint16_t const start_rgb = rgb565(40U, 70U, 48U);
        uint16_t const select_rgb = rgb565(40U, 70U, 48U);
        uint16_t const down_rgb = rgb565(155U, 188U, 15U);
        uint16_t const bar_rgb = rgb565(24U, 40U, 28U);
        uint16_t const hint_rgb = rgb565(155U, 188U, 15U);
        uint16_t start_col = start_rgb;
        uint16_t select_col = select_rgb;

        clear_fb(fb);
        fill_rect(fb, 0U, 0U, (uint32_t)KBSP_LCD_H_RES, GBC_VIEW_Y, bar_rgb);
        draw_text(fb, 12U, 16U, "TAP HERE FOR MENU", hint_rgb);
        blit_2x(fb, lcd);
        if ( (NULL != pad) && pad->start )
        {
            start_col = down_rgb;
        }
        if ( (NULL != pad) && pad->select )
        {
            select_col = down_rgb;
        }
        fill_rect(fb, (uint32_t)GBC_TOUCH_START_X, (uint32_t)GBC_TOUCH_START_Y,
                  (uint32_t)GBC_TOUCH_BTN_W, (uint32_t)GBC_TOUCH_BTN_H, start_col);
        fill_rect(fb, (uint32_t)GBC_TOUCH_SELECT_X, (uint32_t)GBC_TOUCH_START_Y,
                  (uint32_t)GBC_TOUCH_BTN_W, (uint32_t)GBC_TOUCH_BTN_H, select_col);
        draw_text(fb, (uint32_t)GBC_TOUCH_START_X + 36U,
                  (uint32_t)GBC_TOUCH_START_Y + 28U, "START", hint_rgb);
        draw_text(fb, (uint32_t)GBC_TOUCH_SELECT_X + 28U,
                  (uint32_t)GBC_TOUCH_START_Y + 28U, "SELECT", hint_rgb);
        queued = flush_fb(fb);
    }
    return queued;
}

bool gbc_display_present_menu(const uint16_t *lcd, const gbc_menu_t *menu)
{
    uint16_t *fb = NULL;
    bool queued = false;

    if ( (NULL != lcd) && (NULL != menu) && acquire_fb(&fb) )
    {
        uint16_t const dim = rgb565(12U, 18U, 14U);
        uint16_t const hi = rgb565(155U, 188U, 15U);
        uint16_t const fg = rgb565(220U, 230U, 200U);
        uint16_t const sel = rgb565(40U, 70U, 48U);
        uint32_t rows = gbc_menu_rows(menu);
        uint32_t row = 0U;

        clear_fb(fb);
        blit_2x(fb, lcd);
        fill_rect(fb, 16U, 16U, (uint32_t)KBSP_LCD_H_RES - 32U,
                  (uint32_t)KBSP_LCD_V_RES - 32U, dim);
        draw_text(fb, 28U, 28U, "MENU", hi);
        for ( row = 0U; rows > row; row++ )
        {
            char label[40];
            uint32_t const y = (uint32_t)GBC_MENU_LIST_Y + (row * (uint32_t)GBC_UI_ROW_H);
            uint16_t col = fg;

            gbc_menu_label(menu, row, label, sizeof(label));
            if ( row == menu->cursor )
            {
                fill_rect(fb, 24U, y, (uint32_t)KBSP_LCD_H_RES - 48U,
                          (uint32_t)GBC_UI_ROW_H - 4U, sel);
                col = hi;
            }
            draw_text(fb, 36U, y + 12U, label, col);
        }
        queued = flush_fb(fb);
    }
    return queued;
}

bool gbc_display_present_picker(const gbc_picker_t *picker, const char *status)
{
    uint16_t *fb = NULL;
    bool queued = false;

    if ( acquire_fb(&fb) )
    {
        uint16_t const hi = rgb565(155U, 188U, 15U);
        uint16_t const fg = rgb565(220U, 230U, 200U);
        uint16_t const sel = rgb565(40U, 70U, 48U);
        uint16_t const dim = rgb565(24U, 40U, 28U);
        uint32_t rows = 1U;
        uint32_t vis = 0U;

        clear_fb(fb);
        fill_rect(fb, 0U, 0U, (uint32_t)KBSP_LCD_H_RES, 48U, dim);
        draw_text(fb, 12U, 16U, "GBC  ROMS", hi);
        if ( NULL != status )
        {
            draw_text(fb, 12U, 36U, status, fg);
        }
        if ( NULL != picker )
        {
            rows = gbc_picker_rows(picker);
            for ( vis = 0U; GBC_PICKER_ROWS > vis; vis++ )
            {
                uint32_t const idx = picker->scroll + vis;
                uint32_t const y = (uint32_t)GBC_PICKER_LIST_Y
                                   + (vis * (uint32_t)GBC_UI_ROW_H);
                char line[48];
                uint16_t col = fg;

                if ( idx >= rows )
                {
                    break;
                }
                if ( idx == picker->cursor )
                {
                    fill_rect(fb, 8U, y, (uint32_t)KBSP_LCD_H_RES - 16U,
                              (uint32_t)GBC_UI_ROW_H - 4U, sel);
                    col = hi;
                }
                if ( idx < picker->count )
                {
                    char sz[8];

                    size_text(picker->items[idx].size, sz, sizeof(sz));
                    (void)snprintf(line, sizeof(line), "%s  %s",
                                   picker->items[idx].name, sz);
                }
                else
                {
                    (void)snprintf(line, sizeof(line), "EXIT TO KODEOS");
                }
                draw_text(fb, 16U, y + 12U, line, col);
            }
        }
        draw_text(fb, 12U, 470U, "A LOAD   B EXIT", fg);
        queued = flush_fb(fb);
    }
    return queued;
}
