// FreeRTOS with Verino: an interrupt hands events to a task through a queue, and two tasks
// share one SPI bus. Verino does not wrap FreeRTOS; its bus calls lock the bus themselves.
#include <verino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "pins.h"

vr::Pin led{pins::LED, vr::Output};
vr::Pin btn{pins::BTN, vr::InputPullup};
vr::Spi spi{pins::SPI_MAIN};
vr::SpiDevice flash{spi, pins::FLASH_CS, vr::mhz(8)};

static QueueHandle_t events;   // button press times in ms

static void on_press(void*) {  // interrupt: no logging, no bus calls, just hand it over
  uint32_t t = vr::millis();
  BaseType_t woke = pdFALSE;
  xQueueSendFromISR(events, &t, &woke);
  portYIELD_FROM_ISR(woke);
}

static void reader_task(void*) {  // a second task using the same SPI bus as the main task
  for (;;) {
    uint8_t cmd = 0x05, status = 0;  // read status register
    if (flash.write_read(&cmd, 1, &status, 1) == vr::Err::Busy) vr::log::error("SPI busy");
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}

VR_APP() {
  events = xQueueCreate(8, sizeof(uint32_t));
  btn.on_falling(on_press);
  xTaskCreate(reader_task, "reader", 3072, nullptr, 5, nullptr);

  vr::Every blink{500};
  for (;;) {
    uint32_t t;
    if (xQueueReceive(events, &t, pdMS_TO_TICKS(10)) == pdTRUE) {  // waits up to 10 ms, then blinks
      uint8_t cmd = 0x9F, id[3] = {};
      flash.write_read(&cmd, 1, id, 3);
      vr::log::info("press at %u ms, flash id %02x%02x%02x", unsigned(t), id[0], id[1], id[2]);
    }
    if (blink) led.toggle();
  }
}
