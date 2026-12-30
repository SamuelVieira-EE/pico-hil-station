// Step 1: timer alarm blink
#include "pico/stdlib.h"
#include "hardware/timer.h"
#include "hardware/irq.h"

#define LED 25
#define T_US 500000u

static volatile uint32_t t;
static bool on;

static void on_alarm(void) {
    timer_hw->intr = 1u << 0;     // clear flag (write 1)
    on = !on;
    gpio_put(LED, on);
    t += T_US;                    // from last target: no drift, wrap is safe
    timer_hw->alarm[0] = t;
}

int main(void) {
    gpio_init(LED);
    gpio_set_dir(LED, GPIO_OUT);
    hardware_alarm_claim(0);
    irq_set_exclusive_handler(TIMER_IRQ_0, on_alarm);
    hw_set_bits(&timer_hw->inte, 1u << 0);
    irq_set_enabled(TIMER_IRQ_0, true);
    t = timer_hw->timerawl + T_US;
    timer_hw->alarm[0] = t;
    while (true) tight_loop_contents();
}
