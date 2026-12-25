/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gbc_menu.c
 * @brief In-game menu cursor, speed, volume and mute. No SDK calls.
 */
#include "gbc_menu.h"

#include <stdio.h>
#include <string.h>

void gbc_menu_reset(gbc_menu_t *menu)
{
    if ( NULL != menu )
    {
        memset(menu, 0, sizeof(*menu));
        menu->speed = 1U;
        menu->volume = GBC_MENU_VOL_START;
        menu->mute = false;
        menu->page = GBC_MENU_PAGE_ROOT;
    }
}

void gbc_menu_open(gbc_menu_t *menu)
{
    if ( NULL != menu )
    {
        menu->open = true;
        menu->page = GBC_MENU_PAGE_ROOT;
        menu->cursor = 0U;
    }
}

void gbc_menu_close(gbc_menu_t *menu)
{
    if ( NULL != menu )
    {
        menu->open = false;
        menu->page = GBC_MENU_PAGE_ROOT;
        menu->cursor = 0U;
    }
}

uint32_t gbc_menu_rows(const gbc_menu_t *menu)
{
    uint32_t rows = 0U;

    if ( NULL != menu )
    {
        if ( GBC_MENU_PAGE_ROOT == menu->page )
        {
            rows = (uint32_t)GBC_MENU_ROOT_ROWS;
        }
        else
        {
            rows = GBC_MENU_SLOT_ROWS;
        }
    }
    return rows;
}

void gbc_menu_move(gbc_menu_t *menu, int dy)
{
    uint32_t last = 0U;

    if ( NULL == menu )
    {
        return;
    }
    last = gbc_menu_rows(menu);
    if ( 0U == last )
    {
        return;
    }
    last--;
    if ( 0 > dy )
    {
        uint32_t const step = (uint32_t)(-dy);

        if ( menu->cursor > step )
        {
            menu->cursor -= step;
        }
        else
        {
            menu->cursor = 0U;
        }
    }
    else if ( 0 < dy )
    {
        uint32_t const step = (uint32_t)dy;

        if ( (last - menu->cursor) > step )
        {
            menu->cursor += step;
        }
        else
        {
            menu->cursor = last;
        }
    }
}

/**
 * @brief Cycle 1 -> 2 -> 4 -> 1.
 * @param speed The current multiplier.
 * @return The next one.
 */
static uint32_t next_speed(uint32_t speed)
{
    uint32_t next = 1U;

    if ( 1U == speed )
    {
        next = 2U;
    }
    else if ( 2U == speed )
    {
        next = 4U;
    }
    return next;
}

gbc_menu_act_t gbc_menu_activate(gbc_menu_t *menu)
{
    gbc_menu_act_t act = GBC_MENU_ACT_NONE;

    if ( (NULL == menu) || !menu->open )
    {
        return GBC_MENU_ACT_NONE;
    }
    if ( GBC_MENU_PAGE_ROOT == menu->page )
    {
        switch ( menu->cursor )
        {
            case GBC_MENU_RESUME:
            {
                gbc_menu_close(menu);
                act = GBC_MENU_ACT_RESUME;
                break;
            }
            case GBC_MENU_SAVE:
            {
                menu->page = GBC_MENU_PAGE_SAVE;
                menu->cursor = 0U;
                break;
            }
            case GBC_MENU_LOAD:
            {
                menu->page = GBC_MENU_PAGE_LOAD;
                menu->cursor = 0U;
                break;
            }
            case GBC_MENU_SPEED:
            {
                menu->speed = next_speed(menu->speed);
                break;
            }
            case GBC_MENU_VOL_UP:
            {
                if ( (100U - GBC_MENU_VOL_STEP) >= menu->volume )
                {
                    menu->volume = (uint8_t)(menu->volume + GBC_MENU_VOL_STEP);
                }
                else
                {
                    menu->volume = 100U;
                }
                act = GBC_MENU_ACT_AUDIO;
                break;
            }
            case GBC_MENU_VOL_DOWN:
            {
                if ( GBC_MENU_VOL_STEP <= menu->volume )
                {
                    menu->volume = (uint8_t)(menu->volume - GBC_MENU_VOL_STEP);
                }
                else
                {
                    menu->volume = 0U;
                }
                act = GBC_MENU_ACT_AUDIO;
                break;
            }
            case GBC_MENU_MUTE:
            {
                menu->mute = !menu->mute;
                act = GBC_MENU_ACT_AUDIO;
                break;
            }
            case GBC_MENU_EXIT:
            {
                act = GBC_MENU_ACT_EXIT;
                break;
            }
            default:
            {
                break;
            }
        }
    }
    else if ( menu->cursor < GBC_MENU_SLOTS )
    {
        menu->slot = (uint8_t)menu->cursor;
        if ( GBC_MENU_PAGE_SAVE == menu->page )
        {
            act = GBC_MENU_ACT_SAVE;
        }
        else
        {
            act = GBC_MENU_ACT_LOAD;
        }
    }
    else
    {
        menu->page = GBC_MENU_PAGE_ROOT;
        menu->cursor = 0U;
    }
    return act;
}

gbc_menu_act_t gbc_menu_back(gbc_menu_t *menu)
{
    gbc_menu_act_t act = GBC_MENU_ACT_NONE;

    if ( (NULL == menu) || !menu->open )
    {
        return GBC_MENU_ACT_NONE;
    }
    if ( GBC_MENU_PAGE_ROOT != menu->page )
    {
        menu->page = GBC_MENU_PAGE_ROOT;
        menu->cursor = 0U;
    }
    else
    {
        gbc_menu_close(menu);
        act = GBC_MENU_ACT_RESUME;
    }
    return act;
}

void gbc_menu_label(const gbc_menu_t *menu, uint32_t row, char *out, uint32_t cap)
{
    if ( (NULL == out) || (0U == cap) )
    {
        return;
    }
    out[0] = '\0';
    if ( NULL == menu )
    {
        return;
    }
    if ( GBC_MENU_PAGE_ROOT == menu->page )
    {
        switch ( row )
        {
            case GBC_MENU_RESUME:
            {
                (void)snprintf(out, cap, "Resume");
                break;
            }
            case GBC_MENU_SAVE:
            {
                (void)snprintf(out, cap, "Save state");
                break;
            }
            case GBC_MENU_LOAD:
            {
                (void)snprintf(out, cap, "Load state");
                break;
            }
            case GBC_MENU_SPEED:
            {
                (void)snprintf(out, cap, "Speed  x%u", (unsigned)menu->speed);
                break;
            }
            case GBC_MENU_VOL_UP:
            {
                (void)snprintf(out, cap, "Volume up  %u", (unsigned)menu->volume);
                break;
            }
            case GBC_MENU_VOL_DOWN:
            {
                (void)snprintf(out, cap, "Volume down  %u", (unsigned)menu->volume);
                break;
            }
            case GBC_MENU_MUTE:
            {
                if ( menu->mute )
                {
                    (void)snprintf(out, cap, "Mute  on");
                }
                else
                {
                    (void)snprintf(out, cap, "Mute  off");
                }
                break;
            }
            case GBC_MENU_EXIT:
            {
                (void)snprintf(out, cap, "Exit to ROM picker");
                break;
            }
            default:
            {
                break;
            }
        }
    }
    else if ( row < GBC_MENU_SLOTS )
    {
        (void)snprintf(out, cap, "Slot %u", (unsigned)row);
    }
    else
    {
        (void)snprintf(out, cap, "Back");
    }
}
