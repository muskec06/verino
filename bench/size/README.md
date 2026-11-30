# Size benchmark

The same program written three ways, built with PlatformIO, flash and RAM side by side.

| Program | Verino | Arduino | CubeMX + HAL / ESP-IDF |
| --- | --- | --- | --- |
| weather station: BME280, SSD1306, button interrupt, LED, serial log | `examples/weather` (the example itself) | `arduino/src/app` with the Adafruit BME280, SSD1306 and GFX libraries | `cube/src/app` with Bosch's BME280 C API and afiskon's stm32-ssd1306 (STM32 only) |
| LED blink (the fixed cost of each stack) | `verino_blink` | `arduino/src/blink` | `cube/src/blink`, `espidf_blink` |
| Arduino sketches: SSD1306 + GFX, MAX31855, RTClib + DS3231 (`sketch oled/spi/rtc`) | `examples/arduino_*` on Verino's Arduino layer | `arduino/src/sketch_*`, the same sketch without the Verino bus binding, on the stock core | — |

Boards: BlackPill F411CE (STM32F411, Cortex-M4F) and ESP32-DevKitC. Library versions are pinned in
each `platformio.ini`. ESP32 projects use the same `CONFIG_COMPILER_OPTIMIZATION_SIZE=y` except
Arduino, which links the precompiled Arduino-ESP32 core.

```bash
python bench/size/run.py                                  # build all, print the table
python bench/size/run.py --compare bench/size/results.json --max-growth 5
python bench/size/run.py --write-baseline                 # store a release's numbers
```

`results.json` holds the numbers of the last release; CI (`.github/workflows/size.yml`) runs the
benchmark for every tag and on demand, prints the table in the job summary with the change against
`results.json`, and fails when a Verino entry grew by more than 5 %.

## Latest result

Flash / RAM in bytes, 2026-11-19 (before v0.1.0; ESP32 on espressif32 8.0.0 / ESP-IDF 6.1):

| Program | Board | Verino | Arduino | CubeMX + HAL | ESP-IDF | Verino vs Arduino (flash) |
| --- | --- | --- | --- | --- | --- | --- |
| weather | blackpill_f411ce | 14 356 / 1 988 | 39 500 / 1 848 | 31 660 / 2 100 | — | 36 % |
| weather | esp32dev | 157 555 / 15 232 | 308 640 / 24 252 | — | — | 51 % |
| blink | blackpill_f411ce | 7 004 / 616 | 9 936 / 876 | 3 364 / 44 | — | 70 % |
| blink | esp32dev | 135 159 / 13 952 | 254 172 / 22 100 | — | 131 863 / 13 160 | 53 % |

Reading it: on the STM32 the full app is about a third of the Arduino build and under half of the
CubeMX + HAL one, but Verino's fixed cost (blink) is about 3.6 KB above a bare HAL blink. The
symbol sizes (`arm-none-eabi-nm --size-sort`) show where it goes: the log UART (HAL UART driver and
Verino's UART setup, ~1.3 KB), the formatter (`vr::vformat` and float conversion, ~1 KB), pin
routing and the EXTI dispatcher; the clock setup is in both. On the ESP32 Verino adds about 3 KB to
plain ESP-IDF. Moving from ESP-IDF 5.5 to 6.1 made the ESP32 builds 16-18 KB smaller (change note
0007). `run.py` deletes each generated `sdkconfig.<env>` before building: ESP-IDF would otherwise keep
the settings of whichever IDF version created it.

### Arduino sketches on Verino's Arduino layer

The same sketch and the same pinned Adafruit libraries, once on Verino's Arduino layer and once on
the stock core (STM32duino, Arduino-ESP32 on espressif32 8.0.0). Flash / RAM in bytes, 2026-11-30:

| Program | Board | Verino | Arduino | Verino vs Arduino (flash) |
| --- | --- | --- | --- | --- |
| sketch oled | blackpill_f411ce | 20 312 / 2 516 | 32 064 / 1 752 | 63 % |
| sketch oled | esp32dev | 179 623 / 15 652 | 301 028 / 23 676 | 60 % |
| sketch spi | blackpill_f411ce | 15 708 / 1 960 | 19 628 / 1 460 | 80 % |
| sketch spi | esp32dev | 166 347 / 15 172 | 274 248 / 22 276 | 61 % |
| sketch rtc | blackpill_f411ce | 17 140 / 1 604 | 26 468 / 1 524 | 65 % |
| sketch rtc | esp32dev | 156 923 / 13 816 | 292 028 / 23 500 | 54 % |

Flash is 54-80 % of the stock core everywhere, and RAM is lower on the ESP32. On the STM32 static
RAM is within 0.1-0.8 KB of STM32duino. It was about 2 KB higher until delay() and millis() stopped
linking tone(): `arm-none-eabi-nm --size-sort` showed the timer table (`g_tim`, 1 584 B) in every sketch,
even without PWM. Both cores allocate the SSD1306 frame buffer (1 KB) on the heap, so it is in neither number.
