// Verino power warning (opt-in: #include <verino_power.h>). Apache-2.0.
//
//   vr::power::warn(2800);                          // in the app's start: tell when the supply falls below about 2.8 V
//   if (vr::power::fell()) cfg.set("count", n);     // in its loop: save what must survive, once per fall
//
// A capacitor on the supply gives the time between the warning and the end: at a load I, from the warning's level U1 to the lowest working
// voltage U2, t = C * (U1 - U2) / I. Save little, and switch loads off first (the callback runs in an interrupt and is the place for that).
//
// warn(mv) takes the chip's lowest level that is at least mv; level_mv() tells which (typical values, 50 to 100 mV off from chip to chip).
// Err::Invalid: the chip has no such level, or no detector at all. It takes:
//   STM32F1 2.08..2.78 V, F4 and F7 2.04..3.03 V, L4, G4 and G0 2.05..2.90 V, H7 1.86..2.76 V (programmable voltage detector); the C0 and a G030/G070 have none
//   nRF52840 1.7..2.8 V (power-fail comparator); NuMicro M031/M032 2.0 and 2.5 V (brown-out detector)
//   ESP32 2.48..2.80 V, ESP32-C3 2.64..3.27 V, ESP32-S3 2.56..3.30 V. Without a warning ESP-IDF restarts the chip at its one level. warn() moves
//   that detector: it warns first and then, at its lowest level (2.43, 2.51, 2.44 V), resets the chip. The C5 and C6, the i.MX RT: none yet, nor the STM32L1.
// One fall is told once. fell() also looks, at most once a second, whether the supply is back; then the next fall is told again. So call it in
// the loop, not only once. A supply that is low already when warn() is called is told at once.
// Native: native::set_supply_mv() moves the supply, levels are 2.0..3.0 V in steps of 0.1 V.
#pragma once
#include "verino.h"

namespace verino::power {
Err warn(uint32_t mv, void (*on_fall)() = nullptr);   // again: another level
bool fell();            // true once for every fall
bool low();             // told, and not back yet (as fell() saw it last)
uint32_t level_mv();    // 0: off
void off();             // ESP32 family: ESP-IDF's detector as it was
}  // namespace verino::power

// The chip's interrupt handler belongs to the programs that include this header, and only to them: one copy, strong, over the start-up file's weak one.
#if defined(VR_POWER_IMPL)
#elif defined(USE_HAL_DRIVER) || defined(VR_BACKEND_NRF52) || defined(VR_BACKEND_NUMICRO) || defined(VR_BACKEND_SAMD21) || defined(VR_MODE_IOC)
#if defined(VR_BACKEND_NRF52)
#define VR_POWER_IRQ "POWER_CLOCK_IRQHandler"
#elif defined(VR_BACKEND_NUMICRO)
#define VR_POWER_IRQ "BOD_IRQHandler"
#elif defined(VR_BACKEND_SAMD21)
#define VR_POWER_IRQ "SYSCTRL_Handler"
#else
#include "vr_hal.h"
#if defined(STM32H7)
#define VR_POWER_IRQ "PVD_AVD_IRQHandler"
#elif defined(STM32L4) || defined(STM32G4)
#define VR_POWER_IRQ "PVD_PVM_IRQHandler"
#elif defined(STM32G0B1xx) || defined(STM32G0C1xx)
#define VR_POWER_IRQ "PVD_VDDIO2_IRQHandler"
#elif defined(STM32F1) || defined(STM32F4) || defined(STM32F7) || (defined(STM32G0) && defined(PWR_PVD_SUPPORT))
#define VR_POWER_IRQ "PVD_IRQHandler"
#endif
#endif
#if defined(VR_POWER_IRQ)
__asm__(".pushsection .text." VR_POWER_IRQ ",\"axG\",%progbits," VR_POWER_IRQ ",comdat\n"
        ".balign 4\n.globl " VR_POWER_IRQ "\n.thumb_func\n.type " VR_POWER_IRQ ",%function\n" VR_POWER_IRQ ":\n"
        "ldr r0, 1f\nbx r0\n.balign 4\n1: .word vr_power_irq\n.popsection\n");
#endif
#endif
