// Must not compile: STM32F411 has no DAC, so vr::AnalogOut stops the build with a static_assert
// (expect_fail.sh). Programs that do not create an AnalogOut are not affected.
#include <verino.h>

vr::AnalogOut dac{0 * 16 + 4};   // PA4 is the DAC pin on STM32 lines that have one

VR_APP() {
  for (;;) dac.write_mv(1650);
}
