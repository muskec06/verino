# 0047: The i.MX RT sets the clock its timers count

- Status: proposed
- Date: 2027-01-02
- Design version: 0.4
- Phase / task: Simora plan 51/01d
- Affects: src/backends/mcuxpresso.cpp (`vr::Timer`, `vr::AnalogStream`), the platformio.ini files of the examples

## What the design says

A timer runs at the rate it was asked for, on every board, from the same source.

## What we need instead

The same. The examples were built for the i.MX RT with `-DVR_MCUX_GPT_HZ=32000u`, the rate of Renode's GPT model, so that build would have run its timers at the wrong rate on a board. And without the
flag the backend took PERCLK for 24 MHz and set nothing.

`Timer::begin()` and `AnalogStream::begin()` now take PERCLK from the 24 MHz crystal, undivided (CCM_CSCMR1, PERCLK_CLK_SEL and PERCLK_PODF of NXP's device header). The flag is gone from the examples.

## Why

One firmware for the simulation and the board. Simora's GPT follows PERCLK now (51/01c).

## Impact

- API: nothing changed. A build that names another VR_MCUX_GPT_HZ or VR_MCUX_PIT_HZ sets the clock itself, as before.
- PERCLK is the chip's, not the backend's alone: firmware that uses the GPT or the PIT beside Verino finds 24 MHz.
- Checked in Simora, not on a board.
