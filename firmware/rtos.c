// Preemptive priority scheduler, Cortex-M0+
#include "rtos.h"
#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "hardware/structs/systick.h"
#include "hardware/structs/scb.h"
#include "hardware/clocks.h"
#include "hardware/regs/m0plus.h"

#define NTASK 6
#define CANARY 0xDEADBEEFu

typedef struct {
    uint32_t *sp;          // must be first: asm uses it
    uint32_t *low;         // stack bottom (canary)
    void *wait;            // object blocked on, or NULL
    uint32_t wake;
    uint8_t prio, base;
} tcb_t;

static tcb_t tcb[NTASK];
static int cnt;
static volatile uint32_t ticks;
__attribute__((used)) tcb_t *volatile cur;

static void yield(void) {
    scb_hw->icsr = 1u << 28;   // pend PendSV
    __dsb();
    __isb();
}

void rtos_task(void (*fn)(void), uint32_t *stk, int words, uint8_t prio) {
    hard_assert(cnt < NTASK);
    uint32_t *sp = (uint32_t *)((uintptr_t)(stk + words) & ~7u) - 16;
    for (int i = 0; i < 16; i++) sp[i] = 0;
    sp[14] = (uint32_t)fn & ~1u;   // pc
    sp[15] = 0x01000000;           // xPSR thumb bit
    stk[0] = CANARY;
    tcb[cnt++] = (tcb_t){ .sp = sp, .low = stk, .prio = prio, .base = prio };
}

static bool ready(tcb_t *t) {
    return !t->wait && (int32_t)(ticks - t->wake) >= 0;
}

// Highest priority ready task, round robin among equals.
// An idle task that never blocks must exist.
__attribute__((used)) tcb_t *pick(void) {
    if (cur && *cur->low != CANARY) panic("stack overflow");
    int start = cur ? (int)(cur - tcb) : 0;
    tcb_t *best = NULL;
    for (int i = 1; i <= cnt; i++) {
        tcb_t *t = &tcb[(start + i) % cnt];
        if (ready(t) && (!best || t->prio > best->prio)) best = t;
    }
    return best;
}

void isr_systick(void) {
    ticks++;
    yield();
}

__attribute__((naked)) void isr_pendsv(void) {
    __asm volatile(
        ".syntax unified\n"
        "cpsid i\n"
        "ldr r2, =cur\n"
        "ldr r1, [r2]\n"
        "cmp r1, #0\n"
        "beq 1f\n"              // first switch: nothing to save
        "mrs r0, psp\n"
        "subs r0, #32\n"
        "str r0, [r1]\n"
        "stmia r0!, {r4-r7}\n"
        "mov r4, r8\n mov r5, r9\n mov r6, r10\n mov r7, r11\n"
        "stmia r0!, {r4-r7}\n"
        "1:\n"
        "push {r2, lr}\n"
        "bl pick\n"
        "pop {r2, r3}\n"
        "str r0, [r2]\n"
        "ldr r0, [r0]\n"
        "adds r0, #16\n"
        "ldmia r0!, {r4-r7}\n"
        "mov r8, r4\n mov r9, r5\n mov r10, r6\n mov r11, r7\n"
        "msr psp, r0\n"
        "subs r0, #32\n"
        "ldmia r0!, {r4-r7}\n"
        "ldr r0, =0xFFFFFFFD\n"   // return to thread mode on PSP
        "cpsie i\n"
        "bx r0\n"
        ".ltorg\n");
}

// SHPR3: PendSV and SysTick at lowest priority
static void set_low_prio(void) {
    *(io_rw_32 *)(PPB_BASE + M0PLUS_SHPR3_OFFSET) |= 0xC0C00000u;
}

void rtos_start(void) {
    set_low_prio();
    systick_hw->rvr = clock_get_hz(clk_sys) / 1000 - 1;
    systick_hw->cvr = 0;
    systick_hw->csr = 7;
    yield();
    while (true) tight_loop_contents();
}

void rtos_delay(uint32_t ms) {
    uint32_t s = save_and_disable_interrupts();
    cur->wake = ticks + ms;
    yield();
    restore_interrupts(s);   // switch happens here
}

static void block(void *obj, uint32_t s) {
    cur->wait = obj;
    yield();
    restore_interrupts(s);
}

static void wake_all(void *obj) {
    for (int i = 0; i < cnt; i++)
        if (tcb[i].wait == obj) tcb[i].wait = NULL;
}

void mtx_lock(mtx_os_t *m) {
    while (true) {
        uint32_t s = save_and_disable_interrupts();
        if (!m->own) {
            m->own = cur;
            restore_interrupts(s);
            return;
        }
        tcb_t *o = m->own;
        if (o->prio < cur->prio) o->prio = cur->prio;   // inheritance
        block(m, s);
    }
}

// Restores base priority: assumes a task holds one mutex at a time.
void mtx_unlock(mtx_os_t *m) {
    uint32_t s = save_and_disable_interrupts();
    cur->prio = cur->base;
    m->own = NULL;
    wake_all(m);
    yield();
    restore_interrupts(s);
}

bool q_send(queue_os_t *q, uint32_t v) {
    uint32_t s = save_and_disable_interrupts();
    if (q->n == 4) {
        restore_interrupts(s);
        return false;
    }
    q->buf[(q->head + q->n++) % 4] = v;
    wake_all(q);
    yield();
    restore_interrupts(s);
    return true;
}

uint32_t q_recv(queue_os_t *q) {
    while (true) {
        uint32_t s = save_and_disable_interrupts();
        if (!q->n) {
            block(q, s);
            continue;
        }
        uint32_t v = q->buf[q->head];
        q->head = (q->head + 1) % 4;
        q->n--;
        restore_interrupts(s);
        return v;
    }
}
