/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gbc_rom.c
 * @brief Scan sd/gbc, read a ROM into PSRAM and publish it to the frame task.
 *
 * kode_file_read_bytes() stops at 4 MiB. An MBC5 image is 8 MiB, so this
 * file uses kode_file_read_at() in 32 KiB windows, which is the size
 * AO_Storage moves in one request.
 *
 * A listing page holds KODE_FILE_LIST_MAX names. The scan walks every page
 * with kode_file_list_from() so a folder of more than 24 files is complete.
 */
#include "gbc_rom.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "gbc_core.h"
#include "gbc_header.h"
#include "gbc_save.h"
#include "kode.h"
#include "kode_log.h"

/** @brief This file's log tag. */
#define TAG "gbc.rom"

/** @brief One storage window. KODE_SYS_FILE_READ_MAX. */
#define GBC_READ_WINDOW  32768U

/** @brief 0 until the image is fully in PSRAM, then 1. */
static atomic_uint s_published = 0U;

/** @brief 0 until a scan has finished, then 1. */
static atomic_uint s_scanned = 0U;

/** @brief The image. Read by the frame task only after s_published is 1. */
static uint8_t *s_rom = NULL;

/** @brief Bytes at s_rom. */
static uint32_t s_rom_len = 0U;

/** @brief Cartridge RAM from the save file. The core writes it. */
static uint8_t *s_ram = NULL;

/** @brief Bytes at s_ram. */
static uint32_t s_ram_len = 0U;

/** @brief File name of the published ROM, for the save path. */
static char s_name[KODE_FILE_NAME_MAX];

/** @brief File name the next load job will open. */
static char s_ask[KODE_FILE_NAME_MAX];

/** @brief Catalogue filled by the scan job. */
static gbc_picker_t s_catalog;

/**
 * @brief Join sd/gbc and a file name.
 * @param name The file name from a listing.
 * @param out  The path.
 * @param cap  Bytes of out.
 * @return true when it fits.
 */
static bool rom_path(const char *name, char *out, uint32_t cap)
{
    int const wrote = snprintf(out, cap, "%s/%s", GBC_ROM_DIR, name);
    bool ok = false;

    if ( (0 < wrote) && ((uint32_t)wrote < cap) )
    {
        ok = true;
    }
    return ok;
}

/**
 * @brief Read the whole image described by the header.
 * @param path The file.
 * @param hdr  A header already parsed from this file.
 * @param len  Receives the number of bytes read, the header's ROM size.
 * @return The PSRAM block, or NULL. On NULL, kode_error() may say why the read failed.
 */
static uint8_t *read_image(const char *path, const gbc_header_t *hdr, uint32_t *len)
{
    uint8_t *buf = heap_caps_aligned_alloc(16U, hdr->rom_bytes,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint32_t off = 0U;
    bool ok = true;

    if ( NULL == buf )
    {
        KLOG_E(TAG, "no PSRAM for %u byte ROM", (unsigned)hdr->rom_bytes);
        ok = false;
    }
    while ( ok && (off < hdr->rom_bytes) )
    {
        uint32_t cap = GBC_READ_WINDOW;
        uint32_t got = 0U;

        if ( (hdr->rom_bytes - off) < cap )
        {
            cap = hdr->rom_bytes - off;
        }
        if ( !kode_file_read_at(path, off, &buf[off], cap, &got) || (0U == got) )
        {
            KLOG_W(TAG, "ROM read failed at %u", (unsigned)off);
            ok = false;
        }
        else
        {
            off += got;
        }
    }
    if ( !ok && (NULL != buf) )
    {
        heap_caps_free(buf);
        buf = NULL;
    }
    if ( NULL != buf )
    {
        *len = hdr->rom_bytes;
    }
    return buf;
}

/**
 * @brief Drop the published image. Caller holds no reader.
 */
static void drop_image(void)
{
    atomic_store_explicit(&s_published, 0U, memory_order_release);
    if ( NULL != s_rom )
    {
        heap_caps_free(s_rom);
        s_rom = NULL;
    }
    if ( NULL != s_ram )
    {
        heap_caps_free(s_ram);
        s_ram = NULL;
    }
    s_rom_len = 0U;
    s_ram_len = 0U;
    memset(s_name, 0, sizeof(s_name));
}

void gbc_rom_ask(const char *name)
{
    memset(s_ask, 0, sizeof(s_ask));
    if ( (NULL != name) && ('\0' != name[0]) )
    {
        memcpy(s_ask, name, sizeof(s_ask) - 1U);
    }
}

kode_status_t gbc_rom_scan_job(void *arg, uint32_t *value)
{
    uint32_t skip = 0U;
    bool more = true;
    kode_status_t rc = KODE_OK;

    (void)arg;
    if ( NULL == value )
    {
        return KODE_DENIED;
    }
    *value = 0U;
    atomic_store_explicit(&s_scanned, 0U, memory_order_release);
    gbc_picker_reset(&s_catalog);
    while ( more )
    {
        const kode_file_list_t *list = kode_file_list_from(GBC_ROM_DIR, skip);
        uint32_t i = 0U;

        if ( (NULL == list) || (0U == list->count) )
        {
            more = false;
        }
        else
        {
            for ( i = 0U; list->count > i; i++ )
            {
                kode_file_entry_t const *ent = &list->entries[i];

                if ( !ent->is_folder )
                {
                    (void)gbc_picker_add(&s_catalog, ent->name, ent->size);
                }
            }
            skip += list->count;
            more = list->more;
        }
    }
    *value = s_catalog.count;
    atomic_store_explicit(&s_scanned, 1U, memory_order_release);
    if ( s_catalog.truncated )
    {
        KLOG_W(TAG, "kept the first %u ROMs of %s",
               (unsigned)s_catalog.count, GBC_ROM_DIR);
    }
    else
    {
        KLOG_I(TAG, "scan %s: %u ROM(s)", GBC_ROM_DIR, (unsigned)s_catalog.count);
    }
    return rc;
}

kode_status_t gbc_rom_load_job(void *arg, uint32_t *value)
{
    const char *name = s_ask;
    char path[KODE_FILE_PATH_MAX];
    uint8_t lead[GBC_HEADER_MIN_BYTES];
    uint32_t got = 0U;
    gbc_header_t hdr;
    kode_file_status_t st;
    kode_status_t rc = KODE_OK;

    (void)arg;
    if ( NULL == value )
    {
        return KODE_DENIED;
    }
    *value = 0U;
    drop_image();
    if ( ('\0' == name[0]) || !rom_path(name, path, sizeof(path)) )
    {
        KLOG_W(TAG, "ROM path does not fit: %s", name);
        return KODE_DENIED;
    }
    st = kode_file_status(path);
    if ( !st.exists || st.is_folder || (GBC_HEADER_MIN_BYTES > st.size) )
    {
        KLOG_W(TAG, "ROM is not a file long enough to hold a header");
        return KODE_ERROR;
    }
    if ( !kode_file_read_at(path, 0U, lead, sizeof(lead), &got)
        || (sizeof(lead) != got)
        || !gbc_header_parse(lead, got, &hdr) )
    {
        KLOG_W(TAG, "ROM header was refused");
        return KODE_ERROR;
    }
    if ( hdr.rom_bytes > st.size )
    {
        KLOG_W(TAG, "ROM file is %u bytes; the header says %u",
               (unsigned)st.size, (unsigned)hdr.rom_bytes);
        return KODE_ERROR;
    }
    {
        uint32_t rom_len = 0U;
        uint8_t *image = read_image(path, &hdr, &rom_len);
        uint8_t *ram = NULL;
        int64_t saved_clock = -1;
        int64_t live_clock = kode_time_unix();
        unsigned cgb = 0U;
        unsigned rtc = 0U;

        if ( NULL == image )
        {
            rc = KODE_NO_RESOURCES;
        }
        else if ( KODE_OK != gbc_save_load(name, hdr.ram_bytes, &ram, &saved_clock) )
        {
            heap_caps_free(image);
            rc = KODE_ERROR;
        }
        else
        {
            if ( (0 > saved_clock) && (0 <= live_clock) )
            {
                saved_clock = live_clock;
            }
            gbc_core_set_clock(saved_clock);
            s_ram = ram;
            s_ram_len = hdr.ram_bytes;
            memset(s_name, 0, sizeof(s_name));
            memcpy(s_name, name, sizeof(s_name) - 1U);
            s_rom = image;
            s_rom_len = rom_len;
            atomic_store_explicit(&s_published, 1U, memory_order_release);
            *value = rom_len;
            if ( hdr.cgb_capable )
            {
                cgb = 1U;
            }
            if ( hdr.has_rtc )
            {
                rtc = 1U;
            }
            KLOG_I(TAG, "loaded %s \"%s\" %u bytes, cgb %u, rtc %u",
                   name, hdr.title, (unsigned)rom_len, cgb, rtc);
        }
    }
    return rc;
}

kode_status_t gbc_rom_unload_job(void *arg, uint32_t *value)
{
    (void)arg;
    drop_image();
    if ( NULL != value )
    {
        *value = 0U;
    }
    KLOG_I(TAG, "ROM unloaded");
    return KODE_OK;
}

void gbc_rom_catalog(gbc_picker_t *picker)
{
    if ( NULL != picker )
    {
        *picker = s_catalog;
        picker->cursor = 0U;
        picker->scroll = 0U;
    }
}

bool gbc_rom_scanned(void)
{
    return (0U != atomic_load_explicit(&s_scanned, memory_order_acquire));
}

const uint8_t *gbc_rom_data(uint32_t *len)
{
    const uint8_t *rom = NULL;

    if ( 0U != atomic_load_explicit(&s_published, memory_order_acquire) )
    {
        rom = s_rom;
        if ( NULL != len )
        {
            *len = s_rom_len;
        }
    }
    else if ( NULL != len )
    {
        *len = 0U;
    }
    return rom;
}

uint8_t *gbc_rom_ram(uint32_t *len)
{
    uint8_t *ram = NULL;

    if ( 0U != atomic_load_explicit(&s_published, memory_order_acquire) )
    {
        ram = s_ram;
        if ( NULL != len )
        {
            *len = s_ram_len;
        }
    }
    else if ( NULL != len )
    {
        *len = 0U;
    }
    return ram;
}

const char *gbc_rom_name(void)
{
    const char *name = NULL;

    if ( (0U != atomic_load_explicit(&s_published, memory_order_acquire))
        && ('\0' != s_name[0]) )
    {
        name = s_name;
    }
    return name;
}
