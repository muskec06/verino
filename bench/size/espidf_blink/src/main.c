// Size benchmark baseline: LED blink on GPIO2 with plain ESP-IDF.
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
void app_main(void){
  gpio_reset_pin(2); gpio_set_direction(2, GPIO_MODE_OUTPUT);
  int s = 0;
  for(;;){ gpio_set_level(2, s ^= 1); vTaskDelay(pdMS_TO_TICKS(500)); }
}
