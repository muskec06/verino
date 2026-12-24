// Internal to the hardware backends: a per-bus mutex when FreeRTOS runs. Apache-2.0.
// ESP-IDF always has FreeRTOS; STM32 CubeMX mode has it when the .ioc enables it
// (VR_IOC_FREERTOS from tools/ioc.py), stand-alone mode when the project uses verino_rtos.h (rtos_kernel.h). Before the scheduler starts and inside interrupts the
// lock does nothing: there is nobody to wait for, and bus calls do not belong in interrupts.
// Waits are bounded (D-016): a busy bus returns Err::Busy instead of blocking forever.
#pragma once
#include "verino.h"
#include "rtos_kernel.h"

#if defined(ESP_PLATFORM)
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#define VR_RTOS 1
#define VR_IN_ISR() xPortInIsrContext()
#elif defined(VR_IOC_FREERTOS) && VR_IOC_FREERTOS
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#define VR_RTOS 1
#define VR_IN_ISR() ((SCB->ICSR & SCB_ICSR_VECTACTIVE_Msk) != 0)
#elif VR_RTOS_KERNEL
#include "../third_party/freertos/FreeRTOS.h"
#include "../third_party/freertos/semphr.h"
#include "../third_party/freertos/task.h"
#define VR_RTOS 1
#define VR_IN_ISR() ((SCB->ICSR & SCB_ICSR_VECTACTIVE_Msk) != 0)
#else
#define VR_RTOS 0
#endif

namespace verino::detail {

#if VR_RTOS
void rtos_locks_create();   // a backend's log and ADC locks, before the scheduler starts (rtos_app.cpp)
inline bool rtos_running() {
  return !VR_IN_ISR() && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
}

class BusLock {
 public:
  // Called from begin(), before any task shares the bus.
  void create() {
    if (!h_) h_ = xSemaphoreCreateMutexStatic(&buf_);
  }
  bool take(uint32_t ms) {
    if (!h_ || !rtos_running()) return true;
    TickType_t t = pdMS_TO_TICKS(ms);
    return xSemaphoreTake(h_, t ? t : 1) == pdTRUE;
  }
  void give() {
    if (h_ && rtos_running()) xSemaphoreGive(h_);
  }

 private:
  StaticSemaphore_t buf_{};
  SemaphoreHandle_t h_ = nullptr;
};
#else
class BusLock {
 public:
  void create() {}
  bool take(uint32_t) { return true; }
  void give() {}
};
inline bool rtos_running() { return false; }
#endif

// Holds the lock for one bus operation; ok() is false when the wait timed out.
class BusGuard {
 public:
  BusGuard(BusLock& l, uint32_t ms) : l_(l), ok_(l.take(ms)) {}
  ~BusGuard() {
    if (ok_) l_.give();
  }
  BusGuard(const BusGuard&) = delete;
  BusGuard& operator=(const BusGuard&) = delete;
  bool ok() const { return ok_; }

 private:
  BusLock& l_;
  bool ok_;
};

}  // namespace verino::detail
