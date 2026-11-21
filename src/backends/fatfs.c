/* FatFs for vr::fs on STM32 and native (ESP32 links ESP-IDF's own FatFs). Unchanged upstream code: its warnings
   are not Verino's to fix. */
#if !defined(ESP_PLATFORM)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#include "../third_party/fatfs/ff.c.inc"
#pragma GCC diagnostic pop
#endif
