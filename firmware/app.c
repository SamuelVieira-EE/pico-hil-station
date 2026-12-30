// Station firmware: commands, PIO+DMA capture, I2C ACK, latency
#include <stdio.h>
#include "meta.h"
#include "rtos.h"
#include "pico/stdio_usb.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "hardware/clocks.h"
#include "hardware/watchdog.h"

#ifndef VERSION
#define VERSION "1"
#endif

#define LED 25
#define BASE 2       // samples GPIO2..9, bit0 = GPIO2
#define SDA 3
#define SCL 4
#define LAT_IN 8
#define LAT_OUT 9
#define NSAMP (160 * 1024)

static uint32_t buf[NSAMP / 4];
static mtx_os_t out;
static queue_os_t capq;
static volatile uint32_t beats;
static volatile bool ack_on = true;
static volatile bool demo_lock;
static volatile uint32_t demo_pend;   // one bit per demo task

// GPIO ISR: highest priority, runs from RAM
static void __not_in_flash_func(on_gpio)(uint pin, uint32_t ev) {
    static uint8_t n, b, first, mine;
    if (pin == LAT_IN) {
        gpio_put(LAT_OUT, gpio_get(LAT_IN));
        return;
    }
    if (pin == SDA) {
        if (gpio_get(SCL)) { n = 0; b = 0; first = 1; mine = 0; }   // START
        return;
    }
    if (ev & GPIO_IRQ_EDGE_RISE) {
        if (n < 8) b = (b << 1) | gpio_get(SDA);
        n++;
    }
    if (!(ev & GPIO_IRQ_EDGE_FALL)) return;
    if (n == 8) {
        if (first) mine = (b == (0x42 << 1));
        if (mine && (first || ack_on)) gpio_set_dir(SDA, GPIO_OUT);   // ACK
        return;
    }
    if (n == 9) {
        gpio_set_dir(SDA, GPIO_IN);                                   // release
        n = 0; b = 0; first = 0;
    }
}

static void say(const char *s) {
    mtx_lock(&out);
    puts(s);
    mtx_unlock(&out);
}

static void capture(uint32_t rate, uint trig) {
    static uint16_t ins[3];
    ins[0] = pio_encode_wait_pin(true, trig - BASE);
    ins[1] = pio_encode_wait_pin(false, trig - BASE);   // falling edge
    ins[2] = pio_encode_in(pio_pins, 8);
    const pio_program_t prog = { .instructions = ins, .length = 3, .origin = -1 };

    PIO pio = pio0;
    uint off = pio_add_program(pio, &prog);
    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_in_pins(&c, BASE);
    sm_config_set_wrap(&c, off + 2, off + 2);
    sm_config_set_in_shift(&c, true, true, 32);         // first sample = low byte
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / rate);
    pio_sm_init(pio, 0, off, &c);

    int ch = dma_claim_unused_channel(true);
    dma_channel_config d = dma_channel_get_default_config(ch);
    channel_config_set_read_increment(&d, false);
    channel_config_set_write_increment(&d, true);
    channel_config_set_dreq(&d, pio_get_dreq(pio, 0, false));
    dma_channel_configure(ch, &d, buf, &pio->rxf[0], NSAMP / 4, true);

    pio->fdebug = 1u;            // clear RXSTALL for SM0
    pio_sm_set_enabled(pio, 0, true);
    say("ARMED");

    bool lost = false;
    int ms = 0;
    while (dma_channel_is_busy(ch) && ms < 3000) {
        uint32_t st = save_and_disable_interrupts();
        uint32_t f = pio->fdebug;
        // stall while DMA still has work = dropped samples
        if ((f & 1u) && dma_channel_is_busy(ch)) lost = true;
        restore_interrupts(st);
        rtos_delay(1);
        ms++;
    }
    bool late = dma_channel_is_busy(ch);
    pio_sm_set_enabled(pio, 0, false);
    dma_channel_abort(ch);
    dma_channel_unclaim(ch);
    pio_remove_program(pio, &prog, off);

    mtx_lock(&out);
    if (late) puts("ERR TIMEOUT");
    else if (lost) puts("ERR OVERRUN");
    else {
        printf("DATA %d\n", NSAMP);
        fwrite(buf, 1, NSAMP, stdout);
        fflush(stdout);
    }
    mtx_unlock(&out);
}

static void idle_task(void) {
    while (true) __asm volatile("wfi");
}

static void cap_task(void) {
    while (true) {
        uint32_t v = q_recv(&capq);
        capture((v >> 8) * 1000, v & 0xFF);
    }
}

static void run(const char *ln) {
    unsigned khz, pin;
    if (!strcmp(ln, "PING")) say("PONG");
    else if (!strcmp(ln, "LED 1")) { gpio_put(LED, 1); say("OK"); }
    else if (!strcmp(ln, "LED 0")) { gpio_put(LED, 0); say("OK"); }
    else if (!strcmp(ln, "VER")) say("VER " VERSION);
    else if (!strcmp(ln, "ACK 1")) { ack_on = true; say("OK"); }
    else if (!strcmp(ln, "ACK 0")) { ack_on = false; say("OK"); }
    else if (sscanf(ln, "CAP %u %u", &khz, &pin) == 2) {
        if (khz < 1000 || khz > 10000 || pin < 2 || pin > 9) say("ERR");
        else if (!q_send(&capq, (khz << 8) | pin)) say("ERR");
    } else if (!strcmp(ln, "STATS")) {
        mtx_lock(&out);
        printf("BEATS %lu\n", (unsigned long)beats);
        mtx_unlock(&out);
    } else if (!strcmp(ln, "DEMO 0") || !strcmp(ln, "DEMO 1")) {
        demo_lock = ln[5] == '1';
        demo_pend = 3;
    } else if (!strcmp(ln, "CONFIRM")) {
        meta_t m = meta_load();
        m.state = CONFIRMED;
        meta_save(&m);
        say("OK");
    } else if (!strcmp(ln, "BOOT")) {
        say("OK");
        rtos_delay(100);
        watchdog_hw->scratch[0] = BOOT_REQ;
        watchdog_reboot(0, 0, 10);
    } else say("ERR");
}

// one line written slowly, for the mutex demo
static void demo_part(const char *s, uint32_t bit) {
    if (!(demo_pend & bit)) return;
    bool lock = demo_lock;
    if (lock) mtx_lock(&out);
    for (; *s; s++) {
        putchar_raw(*s);
        rtos_delay(1);
    }
    putchar_raw('\n');
    if (lock) mtx_unlock(&out);
    uint32_t st = save_and_disable_interrupts();
    demo_pend &= ~bit;
    restore_interrupts(st);
}

static void cmd_task(void) {
    char ln[32];
    int n = 0;
    while (true) {
        demo_part("BBBBBBBBBBBBBBBB", 1);
        mtx_lock(&out);
        int c = getchar_timeout_us(0);
        mtx_unlock(&out);
        if (c < 0) { rtos_delay(1); continue; }
        if (c != '\n') {
            if (n < 31) ln[n++] = c;
            continue;
        }
        ln[n] = 0;
        n = 0;
        run(ln);
    }
}

static void beat_task(void) {
    int i = 0;
    bool on = false;
    while (true) {
        watchdog_update();
        demo_part("cccccccccccccccc", 2);
        rtos_delay(10);
        if (++i < 50) continue;
        i = 0;
        on = !on;
        gpio_put(LED, on);
        beats++;
    }
}

int main(void) {
    static uint32_t s0[128], s1[512], s2[512], s3[512];
    stdio_init_all();
    stdio_set_translate_crlf(&stdio_usb, false);

    gpio_init(LED);
    gpio_set_dir(LED, GPIO_OUT);
    for (int p = BASE; p <= LAT_IN; p++) {
        gpio_init(p);
        gpio_disable_pulls(p);
    }
    gpio_pull_up(SDA);
    gpio_pull_up(SCL);
    gpio_pull_down(LAT_IN);
    gpio_put(SDA, 0);              // only ever drive low (open drain)
    gpio_init(LAT_OUT);
    gpio_set_dir(LAT_OUT, GPIO_OUT);
    gpio_put(LAT_OUT, gpio_get(LAT_IN));

    gpio_set_irq_enabled_with_callback(SDA, GPIO_IRQ_EDGE_FALL, true, on_gpio);
    gpio_set_irq_enabled(SCL, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true);
    gpio_set_irq_enabled(LAT_IN, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true);
    irq_set_priority(IO_IRQ_BANK0, 0);

    rtos_task(idle_task, s0, 128, 0);
    rtos_task(cap_task, s1, 512, 3);
    rtos_task(cmd_task, s2, 512, 2);
    rtos_task(beat_task, s3, 512, 1);
    rtos_start();
}
