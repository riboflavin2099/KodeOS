/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gbc_list.c
 * @brief ROM name filter and picker cursor. No SDK calls.
 */
#include "gbc_list.h"

#include <string.h>

/**
 * @brief ASCII lower case, for the extension check. Other bytes pass through.
 * @param c The character.
 * @return The lower case letter, or c.
 */
static char lower_ascii(char c)
{
    char out = c;

    if ( ('A' <= c) && ('Z' >= c) )
    {
        out = (char)(c + ('a' - 'A'));
    }
    return out;
}

/**
 * @brief Whether name ends with suf, ignoring ASCII case.
 * @param name The file name.
 * @param suf  The suffix, including the dot.
 * @return true on a match.
 */
static bool suffix_is(const char *name, const char *suf)
{
    size_t const n = strlen(name);
    size_t const m = strlen(suf);
    bool match = false;

    if ( m <= n )
    {
        size_t i = 0U;

        match = true;
        for ( i = 0U; m > i; i++ )
        {
            if ( lower_ascii(name[(n - m) + i]) != lower_ascii(suf[i]) )
            {
                match = false;
            }
        }
    }
    return match;
}

/**
 * @brief Keep the cursor inside the visible window.
 * @param picker The catalogue.
 */
static void clamp_scroll(gbc_picker_t *picker)
{
    uint32_t const rows = gbc_picker_rows(picker);

    if ( picker->cursor < picker->scroll )
    {
        picker->scroll = picker->cursor;
    }
    if ( (picker->scroll + GBC_PICKER_ROWS) <= picker->cursor )
    {
        picker->scroll = (picker->cursor + 1U) - GBC_PICKER_ROWS;
    }
    if ( (rows > GBC_PICKER_ROWS) && ((picker->scroll + GBC_PICKER_ROWS) > rows) )
    {
        picker->scroll = rows - GBC_PICKER_ROWS;
    }
    if ( rows <= GBC_PICKER_ROWS )
    {
        picker->scroll = 0U;
    }
}

bool gbc_list_is_rom(const char *name)
{
    bool rom = false;

    if ( (NULL != name) && ('\0' != name[0]) )
    {
        rom = suffix_is(name, ".gbc") || suffix_is(name, ".gb");
    }
    return rom;
}

void gbc_picker_reset(gbc_picker_t *picker)
{
    if ( NULL != picker )
    {
        memset(picker, 0, sizeof(*picker));
        picker->cursor = 0U;
    }
}

bool gbc_picker_add(gbc_picker_t *picker, const char *name, uint32_t size)
{
    bool kept = false;

    if ( (NULL == picker) || !gbc_list_is_rom(name) )
    {
        return false;
    }
    if ( GBC_LIST_MAX <= picker->count )
    {
        picker->truncated = true;
        return false;
    }
    memset(picker->items[picker->count].name, 0, GBC_LIST_NAME_MAX);
    memcpy(picker->items[picker->count].name, name, GBC_LIST_NAME_MAX - 1U);
    picker->items[picker->count].size = size;
    picker->count++;
    picker->cursor = 0U;
    clamp_scroll(picker);
    kept = true;
    return kept;
}

void gbc_picker_move(gbc_picker_t *picker, int dy)
{
    uint32_t const last = (NULL == picker) ? 0U : picker->count;

    if ( NULL == picker )
    {
        return;
    }
    if ( 0 > dy )
    {
        uint32_t const step = (uint32_t)(-dy);

        if ( picker->cursor > step )
        {
            picker->cursor -= step;
        }
        else
        {
            picker->cursor = 0U;
        }
    }
    else if ( 0 < dy )
    {
        uint32_t const step = (uint32_t)dy;

        if ( (last - picker->cursor) > step )
        {
            picker->cursor += step;
        }
        else
        {
            picker->cursor = last;
        }
    }
    clamp_scroll(picker);
}

uint32_t gbc_picker_rows(const gbc_picker_t *picker)
{
    uint32_t rows = 1U;

    if ( NULL != picker )
    {
        rows = picker->count + 1U;
    }
    return rows;
}

bool gbc_picker_on_exit(const gbc_picker_t *picker)
{
    bool on_exit = true;

    if ( NULL != picker )
    {
        on_exit = (picker->cursor >= picker->count);
    }
    return on_exit;
}

const gbc_rom_ent_t *gbc_picker_selected(const gbc_picker_t *picker)
{
    const gbc_rom_ent_t *ent = NULL;

    if ( (NULL != picker) && (picker->cursor < picker->count) )
    {
        ent = &picker->items[picker->cursor];
    }
    return ent;
}
