/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gbc_list.h
 * @brief ROM names from sd/gbc and the picker cursor. No SDK calls.
 */
#ifndef GBC_LIST_H_
#define GBC_LIST_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Sizes ---- */

/** @brief Bytes of one file name, NUL included. Matches KODE_FILE_NAME_MAX. */
#define GBC_LIST_NAME_MAX  64U

/** @brief ROMs the picker will keep. Extra names on the card are dropped. */
#define GBC_LIST_MAX  128U

/** @brief Rows the picker draws at once, not counting the title. */
#define GBC_PICKER_ROWS  10U

/* ---- A catalogue ---- */

/** @brief One ROM the picker can load. */
typedef struct {
    char     name[GBC_LIST_NAME_MAX]; /**< File name, not a path. */
    uint32_t size;                    /**< Bytes from the listing. 0 when unknown. */
} gbc_rom_ent_t;

/**
 * @brief The ROMs found under sd/gbc, plus the cursor.
 *
 * Cursor `count` is the Exit row, which is always present. Cursor 0 is the
 * first ROM when the folder is not empty.
 */
typedef struct {
    gbc_rom_ent_t items[GBC_LIST_MAX]; /**< The ROMs, in folder order. */
    uint32_t      count;               /**< ROMs in use. */
    uint32_t      cursor;              /**< 0 .. count. count is Exit. */
    uint32_t      scroll;              /**< First visible row, including Exit. */
    bool          truncated;           /**< True when names past GBC_LIST_MAX were skipped. */
} gbc_picker_t;

/* ---- Calls ---- */

/**
 * @brief Whether name ends with .gb or .gbc, ignoring ASCII case.
 * @param name The file name. NULL is not a ROM.
 * @return true on a match.
 */
bool gbc_list_is_rom(const char *name);

/**
 * @brief Empty the catalogue and put the cursor on Exit.
 * @param picker Filled. NULL is ignored.
 */
void gbc_picker_reset(gbc_picker_t *picker);

/**
 * @brief Append a ROM when the name is one and there is room.
 * @param picker The catalogue.
 * @param name   File name.
 * @param size   Bytes from the listing.
 * @return true when the name was kept.
 */
bool gbc_picker_add(gbc_picker_t *picker, const char *name, uint32_t size);

/**
 * @brief Move the cursor by dy rows and keep the selection on screen.
 * @param picker The catalogue.
 * @param dy     Negative is up. The cursor stops at the ends.
 */
void gbc_picker_move(gbc_picker_t *picker, int dy);

/**
 * @brief How many rows the picker shows: the ROMs plus Exit.
 * @param picker The catalogue. NULL is 1.
 * @return count + 1.
 */
uint32_t gbc_picker_rows(const gbc_picker_t *picker);

/**
 * @brief Whether the cursor is on Exit to kodeOS.
 * @param picker The catalogue.
 * @return true when Exit is selected.
 */
bool gbc_picker_on_exit(const gbc_picker_t *picker);

/**
 * @brief The selected ROM, or NULL when Exit is selected or the list is empty.
 * @param picker The catalogue.
 * @return The entry, or NULL.
 */
const gbc_rom_ent_t *gbc_picker_selected(const gbc_picker_t *picker);

#ifdef __cplusplus
}
#endif

#endif /* GBC_LIST_H_ */
