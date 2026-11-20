// Build check of verino_rtos.h on STM32 CubeMX mode with FreeRTOS (not run).
#include <verino.h>
#include <verino_rtos.h>

static vr::Queue<uint16_t, 4> q;
static vr::Mutex m;
static vr::Signal s;
static vr::Task<2048> t{"check", 2, [] {
  if (auto v = q.receive(vr::kForever)) {
    vr::Lock l{m, 5};
    if (l) s.give();
    (void)v;
  }
}};

extern "C" void vr_rtos_check() {
  t.start();
  q.send(1);
  (void)s.wait(10);
  vr::log::warn("stack free %u", unsigned(t.stack_free()));
}
