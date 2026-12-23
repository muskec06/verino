# 0025: Pin solver, board data and W5500 network for the i.MX RT1064 EVK

- **Status:** applied-pending-review
- **Date:** 2026-12-23
- **Design version:** 0.4
- **Phase / task:** Simora 6/06c (the EVK on the workbench)
- **Affects:** design "Pin solver"; tools/pins.py, chipdata/boards, chipdata/nxp

## What the design says

The pin solver covers ESP boards and the stand-alone STM32 lines; note 0022 adds the nRF52840. The i.MX RT (note
0010) had no board file, so its examples name pads by hand.

## What we need instead

`chipdata/boards/mimxrt1064_evk.yaml` (Arduino header, console, LED, button; from Zephyr's board files) and
`tools/pins_imxrt.py`. What a pad can carry comes from `chipdata/nxp/mimxrt1064/pads.yaml`, generated from NXP's pin
data in hal_nxp. Two new keys in board files: `shared` (one pad on two header positions: A4 and D14, A5 and D15) and
`also` (a pad that another part of the board uses: chosen last, with a note).

The backend's ADC and PWM pad tables came from the Teensy 4 core and were marked unverified. A test now compares
them with NXP's data: every entry agrees. The PWM table gains D2, D4 and D5 of the header.

`vr::net` over a W5500 now builds for the i.MX RT (backends/stm32_net.ipp, as on the nRF52840): the wall clock and the
64-bit chip ID (OCOTP CFG0 and CFG1) are in mcuxpresso.cpp.

## Not covered

The backend still does not write the pad multiplexer (plan C-65): in Simora the pads work, a real board needs that
step first; `pads.yaml` names the signals but not the mux values. CAN roles are not solved. The buses, gps and modbus
examples still use pads for LPUART2 that do not carry it (GPIO1_IO00 and IO01); the solver picks GPIO1_IO18 and IO19.

## Impact

tests/test_pins_imxrt.py: each rule with a case it refuses. No change for the other families.
