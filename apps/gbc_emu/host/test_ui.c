/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_ui.c
 * @brief Host checks for ROM list paging and the in-game menu. No SDK.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gbc_list.h"
#include "gbc_menu.h"

static int s_failed = 0;

/**
 * @brief Count one failure.
 * @param cond True when the check passed.
 * @param what What was checked.
 */
static void expect(int cond, const char *what)
{
    if ( !cond )
    {
        fprintf(stderr, "FAIL %s\n", what);
        s_failed++;
    }
}

/**
 * @brief Walk a fake folder in pages of 24, the way kode_file_list_from does.
 * @param picker Receives the ROMs.
 * @param names  File names, including ones that are not ROMs.
 * @param n      How many names.
 */
static void page_folder(gbc_picker_t *picker, const char **names, uint32_t n)
{
    uint32_t skip = 0U;

    gbc_picker_reset(picker);
    while ( skip < n )
    {
        uint32_t i = 0U;
        uint32_t const left = n - skip;
        uint32_t const page = (24U < left) ? 24U : left;

        for ( i = 0U; page > i; i++ )
        {
            (void)gbc_picker_add(picker, names[skip + i], 32768U + skip + i);
        }
        skip += page;
    }
}

int main(void)
{
    gbc_picker_t picker;
    gbc_menu_t menu;
    const char *names[40];
    char buf[16];
    uint32_t i = 0U;
    char label[40];

    expect(!gbc_list_is_rom(NULL), "NULL is not a ROM");
    expect(!gbc_list_is_rom("readme.txt"), "txt is not a ROM");
    expect(!gbc_list_is_rom("saves"), "folder name is not a ROM");
    expect(gbc_list_is_rom("game.gb"), ".gb");
    expect(gbc_list_is_rom("GAME.GBC"), ".GBC case");
    expect(gbc_list_is_rom("scroll.Gb"), ".Gb mixed");

    for ( i = 0U; 40U > i; i++ )
    {
        (void)snprintf(buf, sizeof(buf), "rom%02u.gb", (unsigned)i);
        names[i] = strdup(buf);
    }
    /* Two non-ROM names sit in the first page, so a 24-name window is not 24 ROMs. */
    names[0] = "notes.txt";
    names[1] = "saves";
    page_folder(&picker, names, 40U);
    expect(38U == picker.count, "paged past 24 names, kept 38 ROMs");
    expect(!picker.truncated, "38 ROMs fit");
    expect(0 == strcmp(picker.items[0].name, "rom02.gb"), "first ROM after the two skips");
    expect(0U == picker.cursor, "cursor on the first ROM");
    gbc_picker_move(&picker, 1);
    expect(1U == picker.cursor, "down moves");
    for ( i = 0U; 50U > i; i++ )
    {
        gbc_picker_move(&picker, 1);
    }
    expect(gbc_picker_on_exit(&picker), "cursor stops on Exit");
    expect(NULL == gbc_picker_selected(&picker), "Exit is not a ROM");
    gbc_picker_move(&picker, -100);
    expect(0U == picker.cursor, "up stops at the first ROM");
    expect(0U == picker.scroll, "scroll follows the cursor up");
    for ( i = 0U; 12U > i; i++ )
    {
        gbc_picker_move(&picker, 1);
    }
    expect(picker.scroll > 0U, "scroll follows the cursor down");

    gbc_picker_reset(&picker);
    expect(gbc_picker_on_exit(&picker), "empty folder still has Exit");
    expect(1U == gbc_picker_rows(&picker), "empty rows is Exit only");

    gbc_menu_reset(&menu);
    expect(!menu.open, "menu starts closed");
    expect(1U == menu.speed, "speed x1");
    expect(80U == menu.volume, "volume 80");
    gbc_menu_open(&menu);
    expect(menu.open && (0U == menu.cursor), "open on Resume");
    gbc_menu_move(&menu, 3);
    gbc_menu_label(&menu, menu.cursor, label, sizeof(label));
    expect(0 == strcmp(label, "Speed  x1"), "speed row label");
    expect(GBC_MENU_ACT_NONE == gbc_menu_activate(&menu), "speed cycles in place");
    expect(2U == menu.speed, "speed x2");
    (void)gbc_menu_activate(&menu);
    expect(4U == menu.speed, "speed x4");
    (void)gbc_menu_activate(&menu);
    expect(1U == menu.speed, "speed back to x1");
    menu.cursor = GBC_MENU_VOL_UP;
    expect(GBC_MENU_ACT_AUDIO == gbc_menu_activate(&menu), "volume up is audio");
    expect(90U == menu.volume, "volume 90");
    menu.cursor = GBC_MENU_MUTE;
    (void)gbc_menu_activate(&menu);
    expect(menu.mute, "mute on");
    menu.cursor = GBC_MENU_SAVE;
    (void)gbc_menu_activate(&menu);
    expect(GBC_MENU_PAGE_SAVE == menu.page, "save page");
    expect(4U + 1U == gbc_menu_rows(&menu), "four slots and Back");
    menu.cursor = 2U;
    expect(GBC_MENU_ACT_SAVE == gbc_menu_activate(&menu), "save slot 2");
    expect(2U == menu.slot, "slot 2 remembered");
    expect(GBC_MENU_ACT_NONE == gbc_menu_back(&menu), "B leaves the slot page");
    expect(GBC_MENU_PAGE_ROOT == menu.page, "back on root");
    menu.cursor = GBC_MENU_LOAD;
    (void)gbc_menu_activate(&menu);
    menu.cursor = 0U;
    expect(GBC_MENU_ACT_LOAD == gbc_menu_activate(&menu), "load slot 0");
    (void)gbc_menu_back(&menu);
    menu.cursor = GBC_MENU_EXIT;
    expect(GBC_MENU_ACT_EXIT == gbc_menu_activate(&menu), "exit to picker");
    expect(GBC_MENU_ACT_RESUME == gbc_menu_back(&menu), "B on root resumes");
    expect(!menu.open, "menu closed");

    for ( i = 2U; 40U > i; i++ )
    {
        /* names[0] and names[1] were replaced with string literals. */
    }
    (void)names;

    if ( 0 == s_failed )
    {
        printf("OK ui\n");
        return 0;
    }
    return 1;
}
