# Review 2026-11-20: a FreeRTOS layer, time functions, naming

Input for the next design session. Findings are measured or read from the code; proposals are marked.

## 1. Does Verino need a light C++ layer over FreeRTOS?

Today (`examples/rtos`): Verino does not wrap FreeRTOS. Its bus calls lock the bus themselves (`BusLock`,
bounded waits, D-016); tasks, queues and interrupt hand-over use the FreeRTOS C API directly.

What goes wrong with the raw API, seen in this repository and in typical ESP32 code:

- **Ticks instead of milliseconds.** `pdMS_TO_TICKS` rounds down and the first tick can come at once; Verino's
  own `delay_ms` got this wrong (change 0008). Every `xQueueReceive(q, &x, pdMS_TO_TICKS(10))` in user code has
  the same trap.
- **ISR and task variants.** `xQueueSendFromISR` + `portYIELD_FROM_ISR` vs `xQueueSend`; calling the wrong one
  is a crash or a silent missed wake-up. Verino already knows which context it is in (`VR_IN_ISR`).
- **Untyped queues.** `xQueueCreate(8, sizeof(uint32_t))` and a `void*` receive; a size mismatch is memory
  corruption.
- **Not testable on the host.** Code that calls FreeRTOS cannot run on Verino's native backend, so the task
  logic of an app (the part that goes wrong) has no host test. Tezgah runs it, but slower and only on ESP32.
- **Portability.** ESP-IDF and STM32 CubeMX (CMSIS-RTOS v2 or raw FreeRTOS) differ in headers and config.

What argues against a layer: one more API; the FreeRTOS API is well known (also to LLM agents); a wrapper that
grows into CMSIS-RTOS adds nothing; STM32 stand-alone has no RTOS, so the layer is not available everywhere.

**Proposal (C-14): yes, small and optional.** A separate header `verino_rtos.h` (not in `verino.h`), four
types, milliseconds everywhere, static memory, bounded waits returning `Err::Timeout`, ISR-safe where it
matters, `handle()` on each for everything else:

```cpp
vr::Task<3072> reader{"reader", 5, [] { for (;;) { ...; vr::delay_ms(250); } }};   // stack in bytes, static
vr::Queue<uint32_t, 8> events;                       // typed; send() picks the ISR variant itself
events.send(t);                                      // in an interrupt or a task
std::optional<uint32_t> t = events.receive(10);      // ms; nullopt on timeout
vr::Mutex m;  { vr::Lock l{m, 50}; if (!l) ...; }    // bounded, Err::Timeout through l.err()
vr::Signal ready;  ready.give(); ready.wait(100);    // task notification, ISR-safe give
```

Not in scope: software timers (`vr::Timer` is the hardware one), event groups, stream buffers, priorities
beyond a number, core affinity beyond an optional argument. The native backend implements the four on host
threads so app logic gets host tests. STM32 stand-alone: including the header is a clear `#error`.
Estimated: ~300 lines, native implementation, tests, `examples/rtos` rewritten with it.

## 2. Time functions

| Function | Now | Assessment |
| --- | --- | --- |
| `delay_ms` | fixed (0008): at least ms, ≤ 1 tick more; yields | right default; 1 ms tick in templates |
| `delay_ms(0)` | yield | as Arduino `delay(0)` |
| `delay_us` | busy wait (ESP32 `ets_delay_us`, STM32 DWT/`micros`) | right for µs; holds the core: say "use delay_ms from 1 ms on" in the docs |
| `millis` / `micros` | `uint32_t`, wrap at 49.7 days / 71.6 minutes | as Arduino; `Every` handles the wrap. Proposal: `uptime_us()` (`uint64_t`) for long-running timestamps |
| `Every` | `last_ = now` | drifts: a check 3 ms late moves every later period by 3 ms. Proposal: `last_ += period` with a catch-up limit, so the average rate is exact (the usual advice for sampling loops) |
| periodic task | `vTaskDelayUntil` by hand | would be `vr::Task` + `delay_until` in C-14 |

`delay_ms` inside an interrupt or a `NoIrq` block is a programming error (FreeRTOS behaviour is undefined there, often an abort). Verino could
log it in debug builds (cheap: `VR_IN_ISR()` check).

## 3. Naming and abbreviations

Consistent and worth keeping: namespace `verino` with alias `vr`; types in CamelCase with acronyms as words
(`I2c`, `Spi`, `Uart`, `Pwm`, `AnalogIn`); functions and members in snake_case like the standard library;
units in names (`delay_ms`, `write_mv`, `set_duty_permille`, `timeout_ms`, `temperature_c`, `humidity_pct`,
`pressure_pa`, `rate_hz`); `kName` / `kNoPin` constants; trailing `_` for private members; drivers named after
the part (`Bme280`) with the same verbs (`begin`, `read` → `std::optional`, `ready`, `trigger`).

Inconsistencies found:

1. **`begin()` return type.** Core: `Err` everywhere except `Pin::begin()` (`bool`); drivers: `bool`. Proposal:
   `Pin::begin()` → `Err`; drivers stay `bool` (their failure is "not there"), written down as the rule.
2. **Setters return `bool` or `Err`.** `Pwm::set_duty_permille`, `AnalogOut::write_raw/write_mv` → `bool`;
   bus calls → `Err`. Proposal: `bool` for "value out of range / not started", `Err` only where a bus can fail;
   document it, no change.
3. **Enumerators.** `PinMode` (`vr::Output`, `vr::InputPullup`) and `SpiMode` (`vr::SpiMode0`) are unscoped for
   Arduino-like constructor arguments; `Err`, `Edge` are scoped. Keep; write the rule ("unscoped only for
   constructor arguments").
4. **`millis` / `micros`** break the unit-suffix rule. Keep (Arduino familiarity); listed as the exception.
5. **`NoIrq`.** Abbreviation plus negation; readable once known. Keep; the alternative `CriticalSection` is
   clearer for newcomers but long. No change unless the design session prefers it.
6. **Abbreviation list** (all in use, all standard): ms, us, mv, hz/khz/mhz, pct, pa, c (°C), permille, irq,
   err, addr, cs, sck/mosi/miso, sda/scl, tx/rx. `us` for microseconds is ASCII for µs; keep. Not used and should
   stay out: `cfg`, `buf` in public names, `tmp`, `val`.
7. **Drivers in the global namespace.** `Bme280`, `Ina219`, `Ds3231` could collide with another library's class
   of the same spelling. Low risk today (Adafruit and others use other spellings). Proposal: `drivers.py check`
   warns when a driver class name equals a known library class; no namespace change now (it would make every
   example longer).
8. `vr::log` has `info`, `error`, `fatal`; no `warn`. Proposal: add `warn` (the `[W]` level exists in ESP-IDF
   logs that users already read).

## Outcome (2026-11-20)

- C-14 done as proposed (`src/verino_rtos.h`). Note on `delay_ms`: it was and stays FreeRTOS-based and
  does not busy-wait: the calling task sleeps and other tasks run. It is blocking for the caller, like
  Arduino's `delay()`; the fix in 0008 only changed how long it sleeps.
- C-15 done except `uptime_us()` (dropped, see phase-c.md).

## Naming rules (for the design document)

1. Types CamelCase, acronyms as words (`I2c`, `Spi`); functions, members, fields snake_case.
2. A number with a unit carries the unit in its name (`_ms`, `_us`, `_mv`, `_hz`, `_c`, `_pct`, `_pa`,
   `permille`); exceptions: `millis()`, `micros()` (Arduino).
3. Core `begin()` and bus calls return `Err`; `bool` for "value refused / not started"; drivers' `begin()`
   returns `bool`, their readings `std::optional`.
4. Unscoped enumerators only for constructor arguments that read like Arduino (`vr::Output`, `vr::SpiMode0`);
   everything else `enum class`.
5. Constants `kName`; private members end in `_`; no `cfg`, `buf`, `tmp`, `val` in public names.
