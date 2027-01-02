# 0046: The i.MX RT's I2C really sends a STOP

- Status: proposed
- Date: 2027-01-02
- Design version: 0.4
- Phase / task: Simora plan 51/01
- Affects: src/backends/mcuxpresso.cpp (`kCmdStop`)

## What the design says

An I2C transfer ends with a STOP.

## What we need instead

The same. The backend wrote command 3 to `LPI2C_MTDR`, which receives and discards a byte; a STOP is command 2 (NXP's device header, `LPI2C_MTDR` CMD). The commands now go through the header's own macro.

## Why

Simora's model of the unit had the same wrong number, so the two agreed with each other. NXP's own driver on that model showed it: it waited for a STOP that never came. On a board no transfer
could have ended well.

## Impact

- API: nothing changed.
- Checked in Simora, not on a board: the model takes the header's numbers now, a firmware built before this change fails there, and one built after it passes.
