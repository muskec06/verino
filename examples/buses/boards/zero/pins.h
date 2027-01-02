// Hand-written for the Arduino Zero (PinId = port * 32 + pin; Arduino's schematic and variant file).
#pragma once
#include <verino.h>
namespace pins {
constexpr vr::SpiBus SPI_MAIN{4, 43, 42, 12};  // SERCOM4: SCK PB11, MOSI PB10, MISO PA12 (the ICSP connector)
constexpr vr::PinId FLASH_CS = 18;             // PA18 (D10)
constexpr vr::UartBus UART_GPS{0, 10, 11};     // SERCOM0: TX PA10 (D1), RX PA11 (D0)
}  // namespace pins
