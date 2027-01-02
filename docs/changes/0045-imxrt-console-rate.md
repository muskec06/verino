# 0045: The i.MX RT's log console sets its own rate

- Status: proposed
- Date: 2027-01-02
- Design version: 0.4
- Phase / task: Simora plan 48/02
- Affects: src/backends/mcuxpresso.cpp (`system_init()`, `Uart::begin()`)

## What the design says

The log console runs at 115200 baud on every chip.

## What we need instead

The same. On the i.MX RT the start code turned the console's LPUART on and never wrote its `BAUD` register, so it ran at the rate of the reset: 80 MHz / 16 / 4 = 1.25 Mbaud.
`system_init()` now writes the divider for 115200 baud from `VR_MCUX_UART_CLK_HZ`, by the same function as `Uart::begin()`.

## Why

A terminal at 115200 baud would have shown nothing readable. Renode's own LPUART has no rate, so nothing told it; Simora's model of the unit does (`lpuart1 lacks a baud rate`).

## Impact

- API: nothing changed.
- Checked in Simora, not on a board: every example for the board still passes, with a byte's time on the line.
