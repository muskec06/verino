# 0012: ESP-IDF: the task watchdog stops watching the idle task of the app's core

- **Status:** applied-pending-review
- **Date:** 2026-11-30
- **Design version:** 0.4
- **Phase / task:** Simora S3-04d (found with S3-04b step 5, VL53L0X)
- **Affects:** design document → Core, app start on ESP32; D-056 (watchdog) unchanged

## What the design says

The app runs in ESP-IDF's main task (`VR_APP`); the usual loop polls `vr::Every` (`if (!sample) continue;`).
Nothing is said about the idle task or the default task watchdog.

## What we need instead

`VR_APP` on ESP-IDF calls `detail::system_init()` before the drivers start. It removes the idle task of the
core the app runs on from the task watchdog: `esp_task_wdt_reconfigure` with the sdkconfig timeout and
panic setting and the idle mask without that core (not `esp_task_wdt_delete`, which leaves the watchdog's own
idle mask stale so a later reconfigure by `vr::watchdog` asserts). The idle task of the other core stays watched. `vr::watchdog` (D-056)
already reconfigures the watchdog without idle tasks and watches the app task itself; unchanged.

## Why

A polling loop never blocks, so on its core the idle task (priority 0) never runs and ESP-IDF's default task
watchdog (`CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0`) prints `task_wdt: Task watchdog got triggered` with a
backtrace every 5 s, though nothing is stuck. Seen in Simora on ESP32 and ESP32-C3 in the longer runs of the
spikes i2c-mpu6050, i2c-imu, i2c-misc and i2c-io-rtc; a real board does the same. The loop idiom is in nearly
every example and driver example, so the fix belongs in the core. Arduino-ESP32 does the same for the core its
`loop()` runs on. Running the app at idle priority instead was rejected: ESP-IDF sets
`configIDLE_SHOULD_YIELD 0`, so a busy app would get about half the CPU.

## Impact

`src/verino.h` (ESP `VR_APP` calls `system_init`), `src/backends/espidf.cpp`. A loop that hangs forever is no
longer reported by the default task watchdog; `vr::watchdog` is the way to catch that (as before for the app
task). Idle-task work on that core (freeing deleted tasks, automatic light sleep) still needs the app to block;
Verino Core allocates no tasks, and `vr::sleep` is explicit. Checked in Simora: the i2c-mpu6050 twin (8 s)
prints no `task_wdt` any more, and examples/watchdog still restarts by the watchdog (ESP32, ESP32-C3); no new warnings in `pio run`.

## Questions for the design session

Should the examples block (`vr::delay_ms`) instead of polling, to let the idle task run on battery boards?
