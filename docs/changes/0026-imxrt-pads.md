# 0026: The i.MX RT1064 backend routes its pads

- **Status:** applied-pending-review
- **Date:** 2026-12-23
- **Design version:** 0.4
- **Phase / task:** Phase C / C-65 (Simora 8/02)
- **Affects:** src/backends/mcuxpresso.cpp; tools/update_nxp_pads.py; chipdata/nxp

## What the design says

`begin()` sets up the pins of its unit. The i.MX RT backend (note 0010) did not: it left the pad multiplexer (IOMUXC)
alone, so on a real board no bus, PWM or console signal would have reached a pin. Renode does not look at the pads, so every
scenario passed.

## What we need instead

`src/backends/mcuxpresso_pads.h`, generated from NXP's pin data in hal_nxp by `tools/update_nxp_pads.py`: for UART, I2C, SPI, CAN
and PWM signals the pad, its mode and its input select. Every `begin()` writes the mode, the select and the pad settings:

| Use | Pad settings |
|---|---|
| outputs, SPI clock and data out, UART and CAN TX | the reset values (R0/6, 100 MHz, keeper) |
| UART and CAN RX, SPI data in, counters, `InputPullup`, `OpenDrain` | hysteresis, 100 k pull-up |
| `InputPulldown` / `Input` | hysteresis, 100 k pull-down / no pull |
| I2C | open drain, 22 k pull-up, input path always on (SION) |
| ADC | GPIO mode, no keeper and no pull |

A pad that does not carry the signal is refused with `Err::Invalid` and a log line. That found three examples with such pads:
buses, gps and modbus used GPIO1_IO00 and IO01 for LPUART2 (now IO18 and IO19), and can GPIO1_IO08 and IO09 for FlexCAN1
(now IO24 and IO25; the EVK's transceiver is on FlexCAN2).

LPI2C4's clock gate is CCM_CCGR6 CG12, not CCGR2 CG6 (OCOTP): corrected. All gates are open after a reset, so nothing showed it.

## Not covered

The clock tree (root clocks are still assumed), the boot header, and any run on a board: the pad settings follow the header and
NXP's data, nothing has been measured. The console pad is `VR_LOG_TX_PIN` (GPIO1_IO12) for `VR_LOG_UART_PORT` 1; another
port needs both flags.

## Impact

0.6 to 1.0 KB of flash (timer 4728 to 5436 B, buses 5476 to 6488 B). Simora (8/02) refuses I2C and SPI on this chip without the pads.
