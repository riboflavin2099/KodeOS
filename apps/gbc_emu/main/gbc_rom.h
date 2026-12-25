/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gbc_rom.h
 * @brief Scan sd/gbc, load one cartridge into PSRAM, and release it.
 */
#ifndef GBC_ROM_H_
#define GBC_ROM_H_

#include <stdint.h>

#include "gbc_list.h"
#include "kode_defs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- The card layout ---- */

/** @brief Folder the user copies .gb and .gbc files into. */
#define GBC_ROM_DIR  "sd/gbc"

/* ---- Calls ---- */

/**
 * @brief The worker job: page through sd/gbc and publish every ROM name.
 *
 * A missing card or an empty folder is KODE_OK with value 0. Blocks on the
 * file calls, so it belongs on the worker.
 *
 * @param arg   Unused.
 * @param value Receives the number of ROMs kept.
 * @return KODE_OK when the card was read, including when it held no ROM.
 */
kode_status_t gbc_rom_scan_job(void *arg, uint32_t *value);

/**
 * @brief The worker job: load the ROM whose name was set with gbc_rom_ask().
 *
 * @param arg   Unused. The name comes from gbc_rom_ask().
 * @param value Receives the ROM size in bytes, or 0 when nothing was loaded.
 * @return KODE_OK when the image is published; an error otherwise.
 */
kode_status_t gbc_rom_load_job(void *arg, uint32_t *value);

/**
 * @brief The worker job: drop the published image and free its PSRAM.
 *
 * Call after the battery save has been written. The frame task must stop
 * reading the ROM first: this unpublishes, then frees.
 *
 * @param arg   Unused.
 * @param value Receives 0.
 * @return KODE_OK.
 */
kode_status_t gbc_rom_unload_job(void *arg, uint32_t *value);

/**
 * @brief Remember which file the next load job should open.
 * @param name File name, not a path. Copied.
 */
void gbc_rom_ask(const char *name);

/**
 * @brief Copy the published catalogue into picker, keeping no cursor.
 *
 * Call after the scan job has finished. The picker cursor is reset.
 *
 * @param picker Filled. NULL is ignored.
 */
void gbc_rom_catalog(gbc_picker_t *picker);

/**
 * @brief True once a scan job has published a catalogue, including an empty one.
 * @return The flag.
 */
bool gbc_rom_scanned(void);

/**
 * @brief The published image, if a load job has finished.
 *
 * @param len Receives the size. May be NULL.
 * @return The image, or NULL when none is published.
 */
const uint8_t *gbc_rom_data(uint32_t *len);

/**
 * @brief Cart RAM published with the ROM, or NULL when the cart has none.
 * @param len Receives the size. May be NULL.
 * @return The bytes. Valid while the ROM is published.
 */
uint8_t *gbc_rom_ram(uint32_t *len);

/**
 * @brief File name of the published ROM, not a path.
 * @return The name, or NULL when nothing is published.
 */
const char *gbc_rom_name(void);

#ifdef __cplusplus
}
#endif

#endif /* GBC_ROM_H_ */
