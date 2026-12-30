// Settings example: a boot counter, a name and a calibration struct kept in flash (vr::Settings: NVS on ESP32,
// the last two flash sectors on STM32F4). The program restarts itself twice, so one run shows the values
// surviving a restart.
#include <verino.h>
#include <verino_settings.h>
#include <verino_watchdog.h>   // vr::restart()

struct Calibration {
  float offset_c;
  float gain;
};

vr::Settings cfg{"app"};

VR_APP() {
  uint32_t boots = cfg.get<uint32_t>("boots").value_or(0) + 1;
  cfg.set("boots", boots);
  if (boots == 1) {   // first start after erasing: write the defaults
    cfg.set_str("name", "greenhouse-1");
    cfg.set("cal", Calibration{-0.4f, 1.02f});
  }
  char name[32];
  if (!cfg.get_str("name", name, sizeof name)) vr::log::fatal("SETTINGS name missing");
  Calibration cal = cfg.get<Calibration>("cal").value_or(Calibration{0, 1});
  vr::log::info("SETTINGS boot %u name %s offset %.2f gain %.2f", unsigned(boots), name, cal.offset_c, cal.gain);
  if (boots < 3) {
    vr::delay_ms(200);
    vr::restart();
  }
  vr::log::info("SETTINGS done");
  for (;;) vr::delay_ms(1000);
}
