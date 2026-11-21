// Watchdog example: feed the watchdog three times, then hang. The watchdog restarts the chip; the next start
// reports it and restarts once more by software, so one run shows both reasons.
#include <verino.h>
#include <verino_watchdog.h>

VR_APP() {
  const vr::Reset why = vr::reset_reason();
  vr::log::info("WDT start after %s", vr::reset_name(why));
  if (why == vr::Reset::Watchdog) {
    vr::delay_ms(100);
    vr::restart();
  }
  if (why == vr::Reset::Software) {
    vr::watchdog::begin(1000);
    vr::log::info("WDT done");
    for (;;) {
      vr::delay_ms(300);
      vr::watchdog::feed();
    }
  }
  if (vr::watchdog::begin(1000) != vr::Err::Ok) vr::log::fatal("WDT begin failed");
  for (int i = 1; i <= 3; ++i) {
    vr::delay_ms(600);
    vr::watchdog::feed();
    vr::log::info("WDT fed %d", i);
  }
  vr::log::info("WDT hang");
  for (;;) vr::delay_ms(10);   // no feed: restarted about 1 s later
}
