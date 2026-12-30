// Step 8: A/B bootloader with CRC32 and rollback
#include <stdio.h>
#include "meta.h"
#include "pico/stdio_usb.h"
#include "hardware/watchdog.h"
#include "hardware/structs/scb.h"

static uint32_t crc32(const uint8_t *p, uint32_t n) {
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1));
    }
    return ~c;
}

static bool valid(const meta_t *m, int s) {
    if (!m->len[s] || m->len[s] > SLOT_SIZE) return false;
    return crc32((const uint8_t *)(XIP_BASE + SLOT_OFF(s)), m->len[s]) == m->crc[s];
}

static void jump(int s) {
    // +0x100 skips the app's copy of boot2
    const uint32_t *vt = (const uint32_t *)(XIP_BASE + SLOT_OFF(s) + 0x100);
    scb_hw->vtor = (uint32_t)vt;
    __asm volatile("msr msp, %0\n bx %1" :: "r"(vt[0]), "r"(vt[1]));
}

static void try_boot(void) {
    meta_t m = meta_load();
    if (m.state == TRYING) {          // new image never confirmed
        m.slot ^= 1;
        m.state = CONFIRMED;
        meta_save(&m);
    }
    if (!valid(&m, m.slot)) return;
    if (m.state == PENDING) {
        m.state = TRYING;
        meta_save(&m);
        watchdog_enable(8000, true);
    }
    jump(m.slot);
}

static bool get(uint8_t *p, uint32_t n) {
    while (n--) {
        int c = getchar_timeout_us(2000000);
        if (c < 0) return false;
        *p++ = c;
    }
    return true;
}

static int next_slot(const meta_t *m) {
    return m->len[m->slot] ? m->slot ^ 1 : 0;   // never the active image
}

static void update(uint32_t len, uint32_t crc) {
    static uint8_t buf[FLASH_SECTOR_SIZE];
    meta_t m = meta_load();
    int s = next_slot(&m);
    if (!len || len > SLOT_SIZE) {
        puts("REJECT size");
        return;
    }
    m.len[s] = 0;                                     // invalid while writing
    meta_save(&m);
    puts("READY");
    for (uint32_t i = 0; i < len; i += sizeof buf) {
        uint32_t n = len - i < sizeof buf ? len - i : sizeof buf;
        memset(buf, 0xFF, sizeof buf);
        if (!get(buf, n)) {
            puts("REJECT timeout");
            return;
        }
        uint32_t st = save_and_disable_interrupts();
        flash_range_erase(SLOT_OFF(s) + i, sizeof buf);
        flash_range_program(SLOT_OFF(s) + i, buf, sizeof buf);
        restore_interrupts(st);
        puts("ACK");
    }
    m.len[s] = len;
    m.crc[s] = crc;
    if (!valid(&m, s)) {
        puts("REJECT crc");
        return;
    }
    m.state = m.len[s ^ 1] ? PENDING : CONFIRMED;   // first install: no fallback
    m.slot = s;
    meta_save(&m);
    puts("DONE");
    sleep_ms(100);
    watchdog_reboot(0, 0, 10);
    while (true) tight_loop_contents();
}

int main(void) {
    bool stay = watchdog_hw->scratch[0] == BOOT_REQ;
    watchdog_hw->scratch[0] = 0;
    if (!stay) try_boot();   // returns only if nothing bootable

    stdio_init_all();
    char ln[64];
    int n = 0;
    while (true) {
        int c = getchar_timeout_us(1000);
        if (c < 0) continue;
        if (c != '\n') {
            if (n < 63) ln[n++] = c;
            continue;
        }
        ln[n] = 0;
        n = 0;
        unsigned long len, crc;
        if (!strcmp(ln, "PING")) puts("BOOT");
        else if (!strcmp(ln, "SLOT")) {
            meta_t m = meta_load();
            printf("SLOT %d\n", next_slot(&m));
        }
        else if (!strcmp(ln, "RUN")) watchdog_reboot(0, 0, 10);
        else if (sscanf(ln, "UPD %lu %lx", &len, &crc) == 2) update(len, crc);
        else puts("ERR");
    }
}
