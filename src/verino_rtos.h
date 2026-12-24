// Verino RTOS: a small layer over FreeRTOS for tasks, queues, mutexes and signals. Apache-2.0.
//
//   #include <verino_rtos.h>
//   vr::Queue<uint32_t, 8> events;                      // typed, static memory
//   vr::Task<3072> reader{"reader", 5, [] { for (;;) { ...; vr::delay_ms(250); } }};
//   void on_press(void*) { events.send(vr::millis()); }  // from an interrupt: never waits
//   VR_APP() { reader.start(); if (auto t = events.receive(100)) ...; }
//
// Times are milliseconds and a wait lasts at least the time asked (FreeRTOS ticks round down; change 0008).
// Waits are bounded unless vr::kForever is passed. send() and give() pick the interrupt variant themselves;
// receive(), wait() and lock() belong in tasks. Objects are created on first use, so they can be globals,
// members or locals. Everything else of FreeRTOS stays available through handle().
//
// Where: ESP32 (ESP-IDF); stand-alone STM32, where including this file brings Verino's own FreeRTOS copy into the build
// (static memory only; the app runs in a task of VR_APP_STACK bytes, 4096 by default, at priority 1 as on ESP32);
// STM32 in CubeMX mode with FreeRTOS enabled in the .ioc; and the native backend
// (single-threaded: a wait advances the simulated clock, so timer callbacks and native::drive interrupts
// can fill a queue while a test waits; Task::start() does not run tasks there, test their bodies directly).
#pragma once
#include "verino.h"

#include <optional>
#include <type_traits>

#if defined(ESP_PLATFORM)
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#define VR_RTOS_FREERTOS 1
#elif defined(VR_BACKEND_MCUX) || defined(VR_BACKEND_NRF52)
#error "verino_rtos.h needs FreeRTOS, which Verino does not have on the i.MX RT and nRF52840: use vr::Every and interrupts"
#elif defined(USE_HAL_DRIVER) || defined(VR_MODE_IOC)
#if defined(VR_MODE_IOC)
#include "verino_ioc.h"
#endif
#if defined(VR_IOC_FREERTOS) && VR_IOC_FREERTOS
#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"
#elif defined(VR_MODE_IOC)
#error "verino_rtos.h needs FreeRTOS: enable it in the .ioc (CubeMX mode) and run tools/ioc.py again"
#elif VR_RTOS_KERNEL
#include "third_party/freertos/FreeRTOS.h"
#include "third_party/freertos/queue.h"
#include "third_party/freertos/semphr.h"
#include "third_party/freertos/task.h"
#else
#error "verino_rtos.h: this build has no FreeRTOS. tools/verino_pre.py adds it when a file in src/ or include/ includes verino_rtos.h; set custom_verino_rtos = yes when only a library does"
#endif
#define VR_RTOS_FREERTOS 1
#else
#include "verino_native.h"
#define VR_RTOS_FREERTOS 0
#endif

namespace verino {

constexpr uint32_t kForever = 0xFFFFFFFFu;   // wait without a limit (receive, wait, lock)

namespace detail {

#if VR_RTOS_FREERTOS
#if defined(ESP_PLATFORM)
inline bool in_isr() { return xPortInIsrContext(); }
inline portMUX_TYPE rtos_mux = portMUX_INITIALIZER_UNLOCKED;
struct CreateGuard {   // first-use creation; a task and an interrupt (or the other core) may race for it
  CreateGuard() { portENTER_CRITICAL_SAFE(&rtos_mux); }
  ~CreateGuard() { portEXIT_CRITICAL_SAFE(&rtos_mux); }
};
#else
inline bool in_isr() {   // not xPortIsInsideInterrupt(): the kernel's Cortex-M0 port has none
  uint32_t ipsr;
  __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
  return ipsr != 0;
}
struct CreateGuard {
  CreateGuard() : isr_(in_isr()) {
    if (isr_) mask_ = taskENTER_CRITICAL_FROM_ISR(); else taskENTER_CRITICAL();
  }
  ~CreateGuard() {
    if (isr_) taskEXIT_CRITICAL_FROM_ISR(mask_); else taskEXIT_CRITICAL();
  }
  bool isr_;
  UBaseType_t mask_ = 0;
};
#endif

// At least ms: ceil to whole ticks, + 1 because the first tick can come at once.
inline TickType_t wait_ticks(uint32_t ms) {
  if (ms == kForever) return portMAX_DELAY;
  if (ms == 0) return 0;
  constexpr uint32_t hz = configTICK_RATE_HZ;
  return TickType_t((uint64_t(ms) * hz + 999) / 1000 + 1);
}

inline void yield_from_isr(BaseType_t woke) { portYIELD_FROM_ISR(woke); }
#else
// Native: wait up to ms of simulated time, 1 ms at a time, until ready() holds (timer callbacks and
// native::drive interrupts run while the clock moves). kForever waits at most 60 s, then gives up.
template <typename F>
bool native_wait(uint32_t ms, F ready) {
  if (ms == kForever) ms = 60000;
  for (uint32_t i = 0; !ready(); ++i) {
    if (i >= ms) return false;
    native::advance_ms(1);
  }
  return true;
}
#endif

}  // namespace detail

// ------------------------------------------------------------------ Task

// A task with a static stack of StackBytes bytes. The function runs once; when it returns the task ends.
template <size_t StackBytes = 4096>
class Task {
  static_assert(StackBytes >= 1024, "a task stack below 1 KB overflows on the first log line");
 public:
  using Fn = void (*)();
  // priority: FreeRTOS priority (1 = low; the Verino app task runs at 1 on ESP32, 3 in CubeMX's default task);
  // core: ESP32 core 0 or 1, -1 for any.
  Task(const char* name, uint8_t priority, Fn fn, int core = -1)
      : name_(name), prio_(priority), fn_(fn), core_(core) {}
  Task(const Task&) = delete;
  Task& operator=(const Task&) = delete;

  Err start() {
#if VR_RTOS_FREERTOS
    if (h_) return Err::Ok;
    if (!fn_ || detail::in_isr()) return Err::Invalid;
    constexpr uint32_t depth = sizeof(stack_) / sizeof(StackType_t);   // ESP-IDF counts bytes, FreeRTOS words
#if defined(ESP_PLATFORM)
    h_ = xTaskCreateStaticPinnedToCore(&run, name_, depth, this, prio_, stack_, &tcb_,
                                       core_ < 0 ? tskNO_AFFINITY : BaseType_t(core_));
#else
    h_ = xTaskCreateStatic(&run, name_, depth, this, prio_, stack_, &tcb_);
#endif
    return h_ ? Err::Ok : Err::Invalid;
#else
    log::error("vr::Task %s: tasks do not run on the native backend; test the task body as a function", name_);
    return Err::Invalid;
#endif
  }
  bool running() const {
#if VR_RTOS_FREERTOS
    return h_ && eTaskGetState(h_) != eDeleted;
#else
    return false;
#endif
  }
#if VR_RTOS_FREERTOS
  TaskHandle_t handle() const { return h_; }
  // Bytes of stack never used so far (FreeRTOS high-water mark): size StackBytes from this.
  size_t stack_free() const {
#if defined(ESP_PLATFORM)
    return h_ ? uxTaskGetStackHighWaterMark(h_) : StackBytes;
#else
    return h_ ? uxTaskGetStackHighWaterMark(h_) * sizeof(StackType_t) : StackBytes;
#endif
  }
#endif

 private:
#if VR_RTOS_FREERTOS
  static void run(void* p) {
    static_cast<Task*>(p)->fn_();
    vTaskDelete(nullptr);
  }
  StackType_t stack_[StackBytes / sizeof(StackType_t)];
  StaticTask_t tcb_;
  TaskHandle_t h_ = nullptr;
#endif
  const char* name_;
  [[maybe_unused]] uint8_t prio_;
  Fn fn_;
  [[maybe_unused]] int core_;
};

// ------------------------------------------------------------------ Queue

// N values of T, copied in and out (T must be trivially copyable: numbers, structs of numbers, pointers).
template <typename T, size_t N>
class Queue {
  static_assert(std::is_trivially_copyable_v<T>, "vr::Queue copies values bytewise; use a struct of plain fields");
  static_assert(N > 0, "a queue needs room for one value");
 public:
  Queue() = default;
  Queue(const Queue&) = delete;
  Queue& operator=(const Queue&) = delete;

  // Err::Timeout when the queue stayed full for timeout_ms; from an interrupt it never waits.
  Err send(const T& v, uint32_t timeout_ms = 0) {
#if VR_RTOS_FREERTOS
    QueueHandle_t q = handle();
    if (detail::in_isr()) {
      BaseType_t woke = pdFALSE;
      bool ok = xQueueSendFromISR(q, &v, &woke) == pdTRUE;
      detail::yield_from_isr(woke);
      return ok ? Err::Ok : Err::Timeout;
    }
    return xQueueSend(q, &v, detail::wait_ticks(timeout_ms)) == pdTRUE ? Err::Ok : Err::Timeout;
#else
    if (!detail::native_wait(timeout_ms, [this] { return n_ < N; })) return Err::Timeout;
    buf_[(head_ + n_++) % N] = v;
    return Err::Ok;
#endif
  }
  // The oldest value, or nothing after timeout_ms. Tasks only.
  std::optional<T> receive(uint32_t timeout_ms) {
#if VR_RTOS_FREERTOS
    if (detail::in_isr()) return std::nullopt;
    T v;
    if (xQueueReceive(handle(), &v, detail::wait_ticks(timeout_ms)) != pdTRUE) return std::nullopt;
    return v;
#else
    if (!detail::native_wait(timeout_ms, [this] { return n_ > 0; })) return std::nullopt;
    T v = buf_[head_];
    head_ = (head_ + 1) % N;
    --n_;
    return v;
#endif
  }
  size_t size() {
#if VR_RTOS_FREERTOS
    return detail::in_isr() ? uxQueueMessagesWaitingFromISR(handle()) : uxQueueMessagesWaiting(handle());
#else
    return n_;
#endif
  }
  static constexpr size_t capacity() { return N; }
#if VR_RTOS_FREERTOS
  QueueHandle_t handle() {
    if (!h_) {
      detail::CreateGuard g;
      if (!h_) h_ = xQueueCreateStatic(N, sizeof(T), storage_, &qb_);
    }
    return h_;
  }
#endif

 private:
#if VR_RTOS_FREERTOS
  uint8_t storage_[N * sizeof(T)];
  StaticQueue_t qb_;
  QueueHandle_t h_ = nullptr;
#else
  T buf_[N];
  size_t head_ = 0, n_ = 0;
#endif
};

// ------------------------------------------------------------------ Mutex, Lock

// A mutex with priority inheritance. Not for interrupts (lock() there returns Err::Invalid).
class Mutex {
 public:
  Mutex() = default;
  Mutex(const Mutex&) = delete;
  Mutex& operator=(const Mutex&) = delete;
  Err lock(uint32_t timeout_ms) {
#if VR_RTOS_FREERTOS
    if (detail::in_isr()) return Err::Invalid;
    return xSemaphoreTake(handle(), detail::wait_ticks(timeout_ms)) == pdTRUE ? Err::Ok : Err::Timeout;
#else
    // One thread on native: a held mutex is never released while we wait, so this is a deadlock found.
    if (held_) {
      detail::native_wait(timeout_ms, [] { return false; });
      return Err::Timeout;
    }
    held_ = true;
    return Err::Ok;
#endif
  }
  void unlock() {
#if VR_RTOS_FREERTOS
    xSemaphoreGive(handle());
#else
    held_ = false;
#endif
  }
#if VR_RTOS_FREERTOS
  SemaphoreHandle_t handle() {
    if (!h_) {
      detail::CreateGuard g;
      if (!h_) h_ = xSemaphoreCreateMutexStatic(&sb_);
    }
    return h_;
  }
 private:
  StaticSemaphore_t sb_;
  SemaphoreHandle_t h_ = nullptr;
#else
 private:
  bool held_ = false;
#endif
};

// Holds a mutex for its scope:  vr::Lock l{m, 50}; if (!l) return l.err();
class Lock {
 public:
  Lock(Mutex& m, uint32_t timeout_ms) : m_(m), err_(m.lock(timeout_ms)) {}
  ~Lock() {
    if (err_ == Err::Ok) m_.unlock();
  }
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;
  explicit operator bool() const { return err_ == Err::Ok; }
  Err err() const { return err_; }
 private:
  Mutex& m_;
  Err err_;
};

// ------------------------------------------------------------------ Signal

// "Something happened": give() from a task or an interrupt, wait() in one task. Gives before the wait
// are not counted: several gives wake one wait.
class Signal {
 public:
  Signal() = default;
  Signal(const Signal&) = delete;
  Signal& operator=(const Signal&) = delete;
  void give() {
#if VR_RTOS_FREERTOS
    if (detail::in_isr()) {
      BaseType_t woke = pdFALSE;
      xSemaphoreGiveFromISR(handle(), &woke);
      detail::yield_from_isr(woke);
    } else {
      xSemaphoreGive(handle());
    }
#else
    given_ = true;
#endif
  }
  // true when given (now or within timeout_ms); clears it.
  bool wait(uint32_t timeout_ms) {
#if VR_RTOS_FREERTOS
    if (detail::in_isr()) return false;
    return xSemaphoreTake(handle(), detail::wait_ticks(timeout_ms)) == pdTRUE;
#else
    if (!detail::native_wait(timeout_ms, [this] { return given_; })) return false;
    given_ = false;
    return true;
#endif
  }
#if VR_RTOS_FREERTOS
  SemaphoreHandle_t handle() {
    if (!h_) {
      detail::CreateGuard g;
      if (!h_) h_ = xSemaphoreCreateBinaryStatic(&sb_);
    }
    return h_;
  }
 private:
  StaticSemaphore_t sb_;
  SemaphoreHandle_t h_ = nullptr;
#else
 private:
  bool given_ = false;
#endif
};

}  // namespace verino
