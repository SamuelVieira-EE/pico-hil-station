#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct { void *volatile own; } mtx_os_t;
typedef struct { uint32_t buf[4]; volatile uint8_t head, n; } queue_os_t;

void rtos_task(void (*fn)(void), uint32_t *stk, int words, uint8_t prio);
void rtos_start(void);
void rtos_delay(uint32_t ms);
void mtx_lock(mtx_os_t *m);
void mtx_unlock(mtx_os_t *m);
bool q_send(queue_os_t *q, uint32_t v);   // false if full
uint32_t q_recv(queue_os_t *q);           // blocks if empty
