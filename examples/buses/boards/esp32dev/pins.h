// Generated from verino.yaml (prototype)
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{3, 18, 23, 19};   // SPI3 (VSPI): SCK=GPIO18, MOSI=GPIO23, MISO=GPIO19
constexpr vr::PinId FLASH_CS = 5;               // GPIO5 (strapping, high at boot: fine for CS)
constexpr vr::UartBus UART_GPS{2, 17, 16};      // UART2: TX=GPIO17, RX=GPIO16
}  // namespace pins
