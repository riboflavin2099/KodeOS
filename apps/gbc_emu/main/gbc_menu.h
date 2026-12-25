/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gbc_menu.h
 * @brief In-game menu cursor, speed, volume and mute. No SDK calls.
 */
#ifndef GBC_MENU_H_
#define GBC_MENU_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Pages and rows ---- */

/** @brief Root rows, in the order the menu draws them. */
enum {
    GBC_MENU_RESUME = 0, /**< Close the menu. */
    GBC_MENU_SAVE,       /**< Open the save-slot page. */
    GBC_MENU_LOAD,       /**< Open the load-slot page. */
    GBC_MENU_SPEED,      /**< Cycle x1, x2, x4. */
    GBC_MENU_VOL_UP,     /**< Volume +10, cap 100. */
    GBC_MENU_VOL_DOWN,   /**< Volume -10, floor 0. */
    GBC_MENU_MUTE,       /**< Toggle mute. */
    GBC_MENU_EXIT,       /**< Leave the game for the ROM picker. */
    GBC_MENU_ROOT_ROWS
};

/** @brief Slots on the save and load pages, plus a Back row. */
#define GBC_MENU_SLOTS  4U

/** @brief Rows on a slot page: four slots and Back. */
#define GBC_MENU_SLOT_ROWS  (GBC_MENU_SLOTS + 1U)

/** @brief Volume step, 0 to 100. */
#define GBC_MENU_VOL_STEP  10U

/** @brief Startup volume, matching GBC_AUDIO_VOLUME. */
#define GBC_MENU_VOL_START  80U

/**
 * @brief Which page the menu is on.
 */
typedef enum {
    GBC_MENU_PAGE_ROOT = 0, /**< Resume, savestate, speed, audio, exit. */
    GBC_MENU_PAGE_SAVE,     /**< Slot 0..3, then Back. */
    GBC_MENU_PAGE_LOAD      /**< Slot 0..3, then Back. */
} gbc_menu_page_t;

/**
 * @brief What the frame task should do after A (or a tap) on the current row.
 */
typedef enum {
    GBC_MENU_ACT_NONE = 0, /**< Cursor moved, or a value changed in place. */
    GBC_MENU_ACT_RESUME,   /**< Close the menu and keep playing. */
    GBC_MENU_ACT_SAVE,     /**< Write the slot in `slot`. */
    GBC_MENU_ACT_LOAD,     /**< Read the slot in `slot`. */
    GBC_MENU_ACT_AUDIO,    /**< Volume or mute changed. */
    GBC_MENU_ACT_EXIT      /**< Flush the battery save and return to the picker. */
} gbc_menu_act_t;

/**
 * @brief The open menu. Speed, volume and mute stay when the menu closes.
 */
typedef struct {
    bool            open;   /**< True while the overlay is drawn. */
    gbc_menu_page_t page;   /**< Root, save slots or load slots. */
    uint32_t        cursor; /**< Row on the current page. */
    uint32_t        speed;  /**< 1, 2 or 4. */
    uint8_t         volume; /**< 0 to 100. */
    bool            mute;   /**< True when the speaker is muted. */
    uint8_t         slot;   /**< Slot chosen by the last save or load action. */
} gbc_menu_t;

/* ---- Calls ---- */

/**
 * @brief Closed menu, speed x1, volume 80, mute off.
 * @param menu Filled. NULL is ignored.
 */
void gbc_menu_reset(gbc_menu_t *menu);

/**
 * @brief Open on the root page, cursor on Resume.
 * @param menu The menu.
 */
void gbc_menu_open(gbc_menu_t *menu);

/**
 * @brief Close the overlay. Speed, volume and mute stay.
 * @param menu The menu.
 */
void gbc_menu_close(gbc_menu_t *menu);

/**
 * @brief Move the cursor by dy rows on the current page.
 * @param menu The menu.
 * @param dy   Negative is up. The cursor stops at the ends.
 */
void gbc_menu_move(gbc_menu_t *menu, int dy);

/**
 * @brief How many rows the current page has.
 * @param menu The menu. NULL is 0.
 * @return The row count.
 */
uint32_t gbc_menu_rows(const gbc_menu_t *menu);

/**
 * @brief Activate the current row (A, or a tap on that row).
 * @param menu The menu.
 * @return The action the frame task must carry out.
 */
gbc_menu_act_t gbc_menu_activate(gbc_menu_t *menu);

/**
 * @brief B, or a tap on Back: leave a slot page, or resume from the root.
 * @param menu The menu.
 * @return GBC_MENU_ACT_RESUME when the overlay should close.
 */
gbc_menu_act_t gbc_menu_back(gbc_menu_t *menu);

/**
 * @brief Label for one row of the current page.
 * @param menu The menu.
 * @param row  0 .. rows-1.
 * @param out  Receives a NUL-terminated label.
 * @param cap  Bytes of out.
 */
void gbc_menu_label(const gbc_menu_t *menu, uint32_t row, char *out, uint32_t cap);

#ifdef __cplusplus
}
#endif

#endif /* GBC_MENU_H_ */
