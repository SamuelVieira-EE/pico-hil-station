// Shared by bootloader and app
#pragma once
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/flash.h"
#include "hardware/sync.h"

#define SLOT_SIZE (448u * 1024)
#define SLOT_OFF(s) ((s) ? 0x80000u : 0x10000u)
#define META_OFF 0xF0000u
#define MAGIC 0x48494C31u
#define BOOT_REQ 0xB007B007u
enum { CONFIRMED, PENDING, TRYING };

typedef struct { uint32_t magic, slot, state, len[2], crc[2]; } meta_t;

static inline meta_t meta_load(void) {
    meta_t m;
    memcpy(&m, (const void *)(XIP_BASE + META_OFF), sizeof m);
    if (m.magic != MAGIC) m = (meta_t){ .magic = MAGIC };
    return m;
}

static inline void meta_save(const meta_t *m) {
    static uint8_t pg[FLASH_PAGE_SIZE];
    memset(pg, 0xFF, sizeof pg);
    memcpy(pg, m, sizeof *m);
    uint32_t s = save_and_disable_interrupts();
    flash_range_erase(META_OFF, FLASH_SECTOR_SIZE);
    flash_range_program(META_OFF, pg, sizeof pg);
    restore_interrupts(s);
}
