# 0007: ESP32 on espressif32 8.0.0 (ESP-IDF 6.1)

- **Status:** incorporated (design document v0.4 updated 2026-11-19: SDK, project template, decisions table, A-11 paragraph; D-005)
- **Date:** 2026-11-19
- **Design version:** 0.4
- **Phase / task:** Phase A / A-13
- **Affects:** design document → "SDK", size table; decision D-005 in `docs/design/decisions.yaml`

## What the design says

- ESP-IDF through espressif32@6.13.0 (IDF 5.5); move to 7.x (IDF 6) at the end of phase A, with a change note
  if anything breaks.

## What we did

1. **8.0.0 instead of 7.x.** The registry has 7.0.0–7.1.3 and 8.0.0 (2026-10-19). Both bundle ESP-IDF 6.1.0
   (framework-espidf ~4.60100.0); 8.0.0 also updates the RISC-V toolchain (14.2.0 instead of 8.4.0 in 7.1.3)
   and Arduino-ESP32 to the 3.3 line. Same IDF, newer tools: 8.0.0.
2. **Nothing in Verino broke.** Built with 8.0.0: `examples/weather`, `examples/buses`, `examples/rtos`
   (ESP32), the template flow on ESP32-S3 (`tests/e2e/run.sh`, host tests included) and all 21 driver
   examples. No warnings from Verino code.
3. **One fix, in our pre-script.** The pin solver's checker file lived in `$BUILD_DIR/verino/`; espressif32 8.x
   recreates the build folder on the first configure, so the file written by the first build was gone. It now
   lives in `.pio/verino/<env>/pins.check.yaml`, and the solver also runs when that file is missing.
4. **Size.** ESP-IDF 6.1 costs about 4.5 KB more: plain ESP-IDF blink 150 311 → 154 831 B, Verino blink
   153 383 → 157 903 B (the same +4 520 B), weather 173 679 → 178 763 B. Verino's own share is unchanged.
   Arduino-ESP32 3.3 (same platform): blink +14 335 B, weather −545 B. `bench/size/results.json` holds the
   new numbers.

## Impact

- `espressif32@8.0.0` in the template, the examples, the size benchmark and verino-drivers `tests/hw`.
- D-005 updated. The hardware check (A-12) runs on IDF 6.1.

## Questions for the design session

- None.
