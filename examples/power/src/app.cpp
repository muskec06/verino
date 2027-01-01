// Power example: a meter that counts every 10 ms in RAM and writes its count to flash only when the supply falls. A write every 10 ms would wear
// the flash out within a day. The warning switches the load off first, in the interrupt: what the capacitor holds is for the write.
// The button (low) leaves the warning off.
#include "pins.h"
#include <verino.h>
#include <verino_power.h>
#include <verino_settings.h>
#include <verino_watchdog.h>

namespace {
vr::Settings cfg{"meter"};
vr::Pin button{pins::BUTTON, vr::InputPullup};
vr::Pin load{pins::LOAD, vr::Output};
}  // namespace

VR_APP() {
  uint32_t count = cfg.get<uint32_t>("count").value_or(0);
  if (!button.read()) vr::log::warn("METER without a warning");
  else if (vr::power::warn(2400, [] { load.low(); }) != vr::Err::Ok) vr::log::error("METER: this chip cannot warn");
  vr::log::info("METER start after %s, count %u, warns at %u mV", vr::reset_name(vr::reset_reason()), unsigned(count), unsigned(vr::power::level_mv()));
  load.high();
  bool was_low = false;
  vr::Every step{10};
  for (;;) {
    if (step) ++count;
    if (vr::power::fell()) {
      cfg.set("count", count);
      vr::log::info("METER low, %u saved", unsigned(count));
    }
    if (was_low && !vr::power::low()) {
      vr::log::info("METER supply back");
      load.high();
    }
    was_low = vr::power::low();
    vr::delay_ms(1);
  }
}
