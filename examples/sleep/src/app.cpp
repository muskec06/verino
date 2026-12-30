// Sleep example: each start says why it started, sleeps lightly for 500 ms (RAM and timers kept), then goes
// into deep sleep for 1 s. A counter in RTC memory (VR_KEEP) survives deep sleep; after three starts it stays
// awake. The BOOT button (GPIO0, low when pressed) ends either sleep early. A press that ended the light sleep
// is waited out before deep sleep: a wake pin already at its level wakes the chip again at once.
#include <verino.h>
#include <verino_sleep.h>

#if defined(VR_BACKEND_NRF52)
constexpr vr::PinId kButton = 11;   // nRF52840 DK: BUTTON1, P0.11
#elif defined(VR_BACKEND_NUMICRO)
constexpr vr::PinId kButton = 36;   // NuMaker-M032SE: a button to GND on D2, PC4
#else
constexpr vr::PinId kButton = 0;
#endif
vr::Pin button{kButton, vr::InputPullup};
VR_KEEP uint32_t starts;   // zero after power-on, kept across deep sleep

const char* name(vr::sleep::Wake w) {
  switch (w) {
    case vr::sleep::Wake::PowerOn: return "power-on";
    case vr::sleep::Wake::Timer: return "timer";
    case vr::sleep::Wake::Pin: return "button";
    default: return "other";
  }
}

VR_APP() {
  ++starts;
  vr::log::info("SLEEP start %u after %s", unsigned(starts), name(vr::sleep::reason()));

  uint32_t t0 = vr::millis();
  vr::sleep::light(500, kButton, false);
  vr::log::info("SLEEP light ended by %s after %u ms", name(vr::sleep::reason()), unsigned(vr::millis() - t0));

  while (!button.read()) vr::delay_ms(10);   // still held: wait for the release

  if (starts < 3) {
    vr::log::info("SLEEP deep for 1000 ms");
    vr::sleep::deep(1000, kButton, false);   // does not return
    vr::log::fatal("SLEEP deep sleep refused");
  }
  vr::log::info("SLEEP done");
  for (;;) vr::delay_ms(1000);
}
