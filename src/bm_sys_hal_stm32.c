/*
   +----------------------------------------------------------------------+
   | php-baremetal: stm32-sys-hal                                         |
   +----------------------------------------------------------------------+
   | Copyright (c) 2026 Gianfrancesco Aurecchia                           |
   +----------------------------------------------------------------------+
   | This source file is subject to the MIT license, that is bundled with |
   | this package in the file LICENSE.                                    |
   +----------------------------------------------------------------------+
   | Authors: Gianfrancesco Aurecchia <gianfri@php-baremetal.com>         |
   +----------------------------------------------------------------------+
*/

/* STM32 (Zephyr) sys HAL for ext-sys: restart and deep sleep go through the host's stop (phpbm.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/sys/sys_heap.h>

#include "bm_sys_hal.h"
#include "bm_sys_largest.h"
#include "phpbm.h"

void bm_sys_hal_delay_ms(long ms)
{
    if (ms < 0) {
        ms = 0;
    }
    k_sleep(K_MSEC((int64_t) ms));
}

int64_t bm_sys_hal_now_us(void)
{
    return (int64_t) k_ticks_to_us_floor64((uint64_t) k_uptime_ticks());
}

/* The PHP thread never restarts or sleeps itself: main() does, after the stop. */
void bm_sys_hal_restart(void)
{
    phpbm_after_stop_t after = { .action = PHPBM_AFTER_STOP_RESTART_NOW, .wake_pin = -1 };
    phpbm_request_after_stop(&after);
}

void bm_sys_hal_deep_sleep(int64_t ms, int pin, bool wake_low)
{
    phpbm_after_stop_t after = {
        .action = PHPBM_AFTER_STOP_DEEP_SLEEP,
        .sleep_us = (uint64_t) ms * 1000,
        .wake_pin = pin,
        .wake_level = wake_low ? 0 : 1,
    };
    phpbm_request_after_stop(&after);
}

const char *bm_sys_hal_wake_pin_error(int pin)
{
    (void) pin;
    return "must be null: the stm32 sdk cannot wake from deep sleep on a pin yet";
}

/* No low-power mode yet: the thread sleeps for the timer. */
const char *bm_sys_hal_light_sleep(int64_t ms, int pin, bool wake_low)
{
    (void) pin;
    (void) wake_low;
    if (ms <= 0) {
        return "none";
    }
    k_sleep(K_MSEC(ms));
    return "timer";
}

const char *bm_sys_hal_light_wake_pin_error(int pin)
{
    (void) pin;
    return "must be null: the stm32 sdk cannot wake from light sleep on a pin yet";
}

const char *bm_sys_hal_wake_cause(void) { return phpbm_wake_cause(); }

/* The reset flags, read and cleared once at boot (the chip keeps them until cleared). */
static uint32_t s_reset_cause;
static bool s_reset_known;

static int reset_cause_init(void)
{
    s_reset_known = hwinfo_get_reset_cause(&s_reset_cause) == 0;
    if (s_reset_known) {
        hwinfo_clear_reset_cause();
    }
    return 0;
}
SYS_INIT(reset_cause_init, APPLICATION, 0);

const char *bm_sys_hal_reset_reason(void)
{
    if (!s_reset_known) {
        return "unknown";
    }
    /* Most specific first: a watchdog or brownout reset also sets the pin flag on STM32. */
    if (s_reset_cause & (RESET_WATCHDOG)) {
        return "wdt";
    }
    if (s_reset_cause & RESET_BROWNOUT) {
        return "brownout";
    }
    if (s_reset_cause & RESET_SOFTWARE) {
        return "software";
    }
    if (s_reset_cause & RESET_LOW_POWER_WAKE) {
        return "deepsleep";
    }
    if (s_reset_cause & RESET_DEBUG) {
        return "jtag";
    }
    if (s_reset_cause & RESET_POR) {
        return "poweron";
    }
    if (s_reset_cause & RESET_PIN) {
        return "external";
    }
    return "unknown";
}

const char *bm_sys_hal_chip_model(void) { return phpbm_chip_name(); }

/* The core's clock: SysTick counts CPU cycles on Cortex-M. */
int bm_sys_hal_cpu_freq_mhz(void) { return (int) (sys_clock_hw_cycles_per_sec() / 1000000); }

/* The chip has no MAC address of its own: a locally administered one made from its unique ID (zeros without one). */
void bm_sys_hal_mac(uint8_t out[6])
{
    uint8_t id[16];
    ssize_t len = hwinfo_get_device_id(id, sizeof(id));
    memset(out, 0, 6);
    if (len <= 0) {
        return;
    }
    uint64_t hash = 0xcbf29ce484222325ull; /* FNV-1a */
    for (ssize_t i = 0; i < len; i++) {
        hash = (hash ^ id[i]) * 0x100000001b3ull;
    }
    for (int i = 0; i < 6; i++) {
        out[i] = (uint8_t) (hash >> (8 * i));
    }
    out[0] = (uint8_t) ((out[0] & 0xfe) | 0x02);
}

const char *bm_sys_hal_sdk_version(void) { return phpbm_os_version(); }

/* External RAM: malloc's C heap (PHP's stack and memory pool take the rest of it, the total is all of it).
 * Internal RAM: Zephyr's system heap (k_malloc), 0 when the firmware has none. */
#if defined(CONFIG_HEAP_MEM_POOL_SIZE) && CONFIG_HEAP_MEM_POOL_SIZE > 0
extern struct k_heap _system_heap;
#define HAS_SYSTEM_HEAP 1
#else
#define HAS_SYSTEM_HEAP 0
#endif

static size_t internal_free(void)
{
#if HAS_SYSTEM_HEAP && defined(CONFIG_SYS_HEAP_RUNTIME_STATS)
    struct sys_memory_stats stats;
    if (sys_heap_runtime_stats_get(&_system_heap.heap, &stats) == 0) {
        return stats.free_bytes;
    }
#endif
    return 0;
}

size_t bm_sys_hal_mem_free(bm_sys_mem_t which)
{
    return which == BM_SYS_MEM_PSRAM ? phpbm_memory_heap_free() : internal_free();
}

size_t bm_sys_hal_mem_total(bm_sys_mem_t which)
{
    if (which == BM_SYS_MEM_PSRAM) {
        return phpbm_memory_external();
    }
#if HAS_SYSTEM_HEAP
    return CONFIG_HEAP_MEM_POOL_SIZE;
#else
    return 0;
#endif
}

static bool try_malloc(size_t size, void *ctx)
{
    (void) ctx;
    void *p = malloc(size);
    if (p == NULL) {
        return false;
    }
    free(p);
    return true;
}

#if HAS_SYSTEM_HEAP
static bool try_k_malloc(size_t size, void *ctx)
{
    (void) ctx;
    void *p = k_malloc(size);
    if (p == NULL) {
        return false;
    }
    k_free(p);
    return true;
}
#endif

size_t bm_sys_hal_mem_largest(bm_sys_mem_t which)
{
    if (which == BM_SYS_MEM_PSRAM) {
        return bm_sys_largest_search(phpbm_memory_heap_free(), try_malloc, NULL);
    }
#if HAS_SYSTEM_HEAP
    return bm_sys_largest_search(internal_free(), try_k_malloc, NULL);
#else
    return 0;
#endif
}
