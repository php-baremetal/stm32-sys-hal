# stm32-sys-hal

The STM32 side of [ext-sys](package:php-baremetal/ext-sys): it implements the neutral sys HAL
(`bm_sys_hal.h`, shipped by ext-sys) with Zephyr and the SDK host's `phpbm.h`. It adds no PHP API of its own.

| Property | Value |
| --- | --- |
| Type | `bm-hal` |
| Platform | `stm32` (`extra.baremetal.platform`) |
| Provides | `php-baremetal/sys-hal` |
| Zephyr configuration (`zephyr-kconfig`) | `zephyr.conf`: `CONFIG_HWINFO=y` |

`phpbm.h` comes from the php-stm32-sdk firmware host, which every phpbm firmware on STM32 has. The HAL calls it to
restart and to deep sleep after the program stops, and to read the wake cause, the chip name and the external
RAM. It therefore only builds inside a phpbm project.

## Install

You do not require it. ext-sys requires the virtual `php-baremetal/sys-hal`, and conductor adds this package when
the project's SDK is on the `stm32` platform (`"sdk": "stm32@^0.1"`). Require the extension:

```bash
composer require php-baremetal/ext-sys
```

The functions are documented in [ext-sys](package:php-baremetal/ext-sys#docs/overview.md).

## What it does on STM32

| ext-sys function | STM32 implementation |
| --- | --- |
| `sys_delay()`, `delay()` | `k_sleep()` |
| `sys_uptime_ms()`, `sys_micros()` | `k_uptime_ticks()` |
| `sys_restart()` | `phpbm_request_after_stop()` with a restart: the script ends like `exit()`, then `main()` reboots |
| `sys_deep_sleep()` | `phpbm_request_after_stop()` with a deep sleep: after the stop `main()` waits for the timer, then reboots; the next start reports wake cause `"timer"` |
| `sys_light_sleep()` | `k_sleep()` for the timer, returns `"timer"`; `"none"` without a timer |
| `sys_wake_cause()` | `"timer"` after a deep sleep, `"none"` otherwise |
| `sys_reset_reason()` | `hwinfo_get_reset_cause()`, read and cleared once at boot |
| `sys_chip_model()` | the chip's name from the SDK (`STM32H747`) |
| `sys_cpu_freq_mhz()` | `sys_clock_hw_cycles_per_sec()` (SysTick counts CPU cycles) |
| `sys_mac()` | a locally administered address made from the chip's unique ID (`hwinfo_get_device_id()`) |
| `sys_idf_version()` | the Zephyr version (`Zephyr 4.4.2`) |
| `sys_psram_*()` | the external RAM (SDRAM): size of all of it; free and largest free block of the C heap (`malloc`), the part PHP's stack and memory pool do not take |
| `sys_heap_*()` | Zephyr's system heap (`k_malloc`) in internal RAM: 0 when the firmware has none |

What users notice:

- **No low-power mode yet.** Deep sleep waits with the chip running and then restarts, so the program sees the
  same sequence as on ESP32 (stop, wake by timer, start from the top), but the board draws its normal current.
  Light sleep is a plain wait. A deep sleep with no timer stops the board until it is reset.
- **No wake pins.** `sys_deep_sleep()` and `sys_light_sleep()` with a pin throw a `ValueError`.
- **No MAC address of the chip's own.** STM32 chips have none: `sys_mac()` derives a stable, locally administered
  address from the unique ID, the same on every start of the same chip.

## License

MIT. The package also ships `AI_USAGE.md` and a `CHANGELOG.md`.
