// Button example: each press (falling edge, on an interrupt) toggles the LED and logs the count.
#include <verino.h>

namespace {
#if defined(ESP_PLATFORM)
constexpr vr::PinId kLed = 2, kBtn = 0;              // GPIO2, GPIO0 (BOOT button on most boards)
#elif defined(VR_BACKEND_NRF52)
constexpr vr::PinId kLed = 13, kBtn = 11;             // nRF52840 DK: LED1 (P0.13, active low), BUTTON1 (P0.11)
#elif defined(VR_BACKEND_NUMICRO)
constexpr vr::PinId kLed = 1 * 16 + 14, kBtn = 2 * 16 + 4;   // NuMaker-M032SE: red LED (PB14, active low); a button to GND on D2 (PC4), the board has none
#elif defined(VR_BACKEND_MCUX)
constexpr vr::PinId kLed = 9, kBtn = 4 * 32 + 0;      // MIMXRT1064-EVK: GPIO1_IO09 (USER LED D18), GPIO5_IO00 (WAKEUP, USER button SW8)
#elif defined(STM32G0) || defined(VR_BOARD_NUCLEO_F401RE) || defined(VR_BOARD_NUCLEO_L476RG)
constexpr vr::PinId kLed = 0 * 16 + 5, kBtn = 2 * 16 + 13;   // Nucleo-64: PA5 (LD2/LD4), PC13 (B1, pulled up)
#else
constexpr vr::PinId kLed = 2 * 16 + 13, kBtn = 0;    // PC13 (on-board LED, active low), PA0 (KEY)
#endif
vr::Pin led{kLed, vr::Output};
vr::Pin btn{kBtn, vr::InputPullup};
volatile unsigned g_presses = 0;
}  // namespace

VR_APP() {
  btn.on_falling([] { g_presses = g_presses + 1; });
  unsigned seen = 0;
  bool on = false;
  vr::log::info("BTN ready");
  for (;;) {
    if (g_presses != seen) {
      seen = g_presses;
      on = !on;
      led.write(on);
      vr::log::info("BTN press %u led %s", seen, on ? "on" : "off");
    }
    vr::delay_ms(5);
  }
}
