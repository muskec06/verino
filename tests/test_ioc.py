"""tools/ioc.py: .ioc parsing, generated files, main.c patch."""
import importlib.util
import shutil
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location("ioc", ROOT / "tools" / "ioc.py")
ioc = importlib.util.module_from_spec(spec)
sys.modules["ioc"] = ioc  # dataclasses look the module up
spec.loader.exec_module(ioc)

FIXTURE = ROOT / "tests" / "cubemx_f411" / "blackpill.ioc"

# Hand-written in the CubeMX format: an L1 board with the cases a real project has
# (DMA RX in user code, USART without interrupt, TIM6 time base, odd labels, SWD pin as GPIO).
TRICKY = """#MicroXplorer Configuration settings - do not modify
Dma.Request0=USART1_RX
Mcu.Family=STM32L1
Mcu.UserName=STM32L152V8Tx
NVIC.TimeBase=TIM6_IRQn
NVIC.USART1_IRQn=true\\:0\\:0\\:false\\:false\\:true\\:true\\:true
NVIC.EXTI9_5_IRQn=true\\:0\\:0\\:false\\:false\\:true\\:true\\:true
PA1.GPIO_Label=STATUS LED
PA1.Signal=GPIO_Output
PA13.GPIO_Label=2ND
PA13.Signal=GPIO_Output
PB0.GPIO_Label=TIM1
PB0.Signal=GPIO_Input
PB1.GPIO_Label=STATUS LED
PB1.Signal=GPIO_Input
PB5.GPIO_Label=DRDY
PB5.GPIO_ModeDefaultEXTI=GPIO_MODE_IT_RISING
PB5.Signal=GPXTI5
PC0.GPIO_Label=ALERT
PC0.Signal=GPXTI0
PA9.Signal=USART1_TX
PA10.Signal=USART1_RX
PA2.Signal=USART2_TX
PA3.Signal=USART2_RX
PB6.Signal=I2C1_SCL
PB7.Signal=I2C1_SDA
PB10.Signal=I2C2_SCL
PB11.Signal=I2C2_SDA
PA5.Signal=SPI1_SCK
PA7.Signal=SPI1_MOSI
VP_SYS_VS_tim6.Signal=SYS_VS_tim6
ProjectManager.MainLocation=Core/Src
"""


def tricky(tmp_path):
    p = tmp_path / "tricky.ioc"
    p.write_text(TRICKY)
    return ioc.parse(p)


def test_fixture_pins_and_buses():
    i = ioc.parse(FIXTURE)
    assert [(p.name, p.label) for p in i.pins if p.label] == [("PA0", "BTN"), ("PA1", "POT"), ("PA6", "ENC_A"),
                                                               ("PA7", "ENC_B"), ("PB10", "DIM"), ("PC13", "LED")]
    adc = i.adcs[1]
    assert adc.handle == "hadc1" and [(p.name, ch) for p, ch in adc.pins] == [("PA1", 1)] and adc.owner == ""
    uart = i.buses[("UART", 1)]
    assert uart.irq and not uart.dma_rx and ioc.uart_rx_ok(uart)
    assert i.exti_irq == {0} and i.timebase_systick


def test_fixture_outputs_are_committed_and_current(tmp_path):
    # The generated files in tests/cubemx_f411 must be what tools/ioc.py produces today.
    i = ioc.parse(FIXTURE)
    h, _ = ioc.render_pins_h(i)
    base = FIXTURE.parent
    assert (base / "include" / "pins.h").read_text() == h
    assert (base / "include" / "verino_ioc.h").read_text() == ioc.render_ioc_h(i)
    assert (base / "src" / "verino_ioc.c").read_text() == ioc.render_ioc_c(i, 1)


def test_uart_rx_rules(tmp_path):
    i = tricky(tmp_path)
    u1, u2 = i.buses[("UART", 1)], i.buses[("UART", 2)]
    assert u1.irq and u1.dma_rx and not ioc.uart_rx_ok(u1)   # DMA belongs to user code
    assert not u2.irq and not ioc.uart_rx_ok(u2)             # no NVIC vector
    h = ioc.render_ioc_h(i)
    assert "#define VR_IOC_UART_RX_MASK 0x0u" in h
    assert "#define VR_IOC_TIMEBASE_SYSTICK 0" in h
    pins_h, _ = ioc.render_pins_h(i)
    assert "RX: DMA in user code, not for vr::Uart" in pins_h
    assert "RX: USART interrupt off in NVIC, not for vr::Uart" in pins_h


def test_labels_are_sanitised_and_checked(tmp_path):
    i = tricky(tmp_path)
    h, warns = ioc.render_pins_h(i)
    assert "constexpr vr::PinId STATUS_LED = 0 * 16 + 1;" in h
    assert "constexpr vr::PinId P_2ND = 0 * 16 + 13;" in h          # leading digit
    assert "constexpr vr::PinId TIM1_PIN = 1 * 16 + 0;" in h        # CMSIS macro name
    assert any("used on PA1 and PB1" in w for w in warns)          # duplicate label
    assert any("SWD" in w for w in i.warnings)                     # PA13 as GPIO


def test_exti_mask_needs_the_nvic_vector(tmp_path):
    i = tricky(tmp_path)
    h, warns = ioc.render_pins_h(i)
    assert "// PB5 EXTI rising" in h
    assert "#define VR_IOC_EXTI_MASK 0x20u" in ioc.render_ioc_h(i)  # line 5 on, line 0 vector off
    assert any("ALERT" in w and "NVIC" in w for w in warns)


def test_buses_aliases_and_tables(tmp_path):
    i = tricky(tmp_path)
    h, _ = ioc.render_pins_h(i)
    assert "I2C_MAIN" not in h                                      # two I2C buses: no alias
    assert "constexpr vr::SpiBus SPI1_BUS{1, 0 * 16 + 5, 0 * 16 + 7, vr::kNoPin};" in h
    assert "constexpr vr::SpiBus SPI_MAIN = SPI1_BUS;" in h
    c = ioc.render_ioc_c(i, None)
    assert "{[1] = &hi2c1, [2] = &hi2c2}" in c
    assert "vr_ioc_log_uart = 0;" in c


def test_shared_irq_names():
    assert ioc.uart_irq_ports("USART3_4_LPUART1_IRQn") == [3, 4]   # G0
    assert ioc.exti_lines("EXTI4_15_IRQn") == list(range(4, 16))
    assert ioc.exti_lines("EXTI15_10_IRQn") == list(range(10, 16))


MAIN_C = """#include "main.h"
/* USER CODE BEGIN PFP */
/* USER CODE END PFP */
int main(void)
{
  HAL_Init();
  MX_GPIO_Init();
  /* USER CODE BEGIN 2 */
  my_init();
  /* USER CODE END 2 */
  while (1) {}
}
"""


def test_patch_main_is_idempotent_and_keeps_user_code():
    once, notes = ioc.patch_main(MAIN_C)
    assert len(notes) == 2
    assert once.index("my_init();") < once.index(ioc.CALL) < once.index("USER CODE END 2")
    assert "  " + ioc.CALL in once                                   # keeps the indentation
    twice, notes2 = ioc.patch_main(once)
    assert twice == once and notes2 == []


def test_patch_main_needs_user_code_blocks():
    with pytest.raises(SystemExit):
        ioc.patch_main("int main(void) { while (1) {} }")


def test_init_writes_a_platformio_project(tmp_path):
    shutil.copy(FIXTURE, tmp_path / "x.ioc")
    (tmp_path / "Core" / "Src").mkdir(parents=True)
    (tmp_path / "Core" / "Inc").mkdir()
    (tmp_path / "Core" / "Src" / "main.c").write_text(MAIN_C)
    text = (tmp_path / "x.ioc").read_text().replace("MainLocation=src", "MainLocation=Core/Src")
    (tmp_path / "x.ioc").write_text(text)
    report = ioc.init(ioc.parse(tmp_path / "x.ioc"), "blackpill_f411ce", 1, "symlink://../verino")
    ini = (tmp_path / "platformio.ini").read_text()
    assert "src_dir = Core" in ini and "custom_verino_pins = ioc" in ini
    assert "board_build.stm32cube.custom_system_setup = yes" in ini
    assert (tmp_path / "tools" / "verino_pre.py").is_file()
    assert (tmp_path / "Core" / "Inc" / "pins.h").is_file()
    assert any("wrote platformio.ini" in r for r in report)


RTOS_MAIN_C = """#include "main.h"
/* USER CODE BEGIN PFP */
/* USER CODE END PFP */
int main(void)
{
  HAL_Init();
  MX_GPIO_Init();
  /* USER CODE BEGIN 2 */
  /* USER CODE END 2 */
  osKernelInitialize();
  defaultTaskHandle = osThreadNew(StartDefaultTask, NULL, &defaultTask_attributes);
  osKernelStart();
  while (1) {}
}
void StartDefaultTask(void *argument)
{
  /* USER CODE BEGIN 5 */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END 5 */
}
"""


def rtos_ioc(tmp_path, stack=128):
    text = TRICKY + f"Mcu.IP9=FREERTOS\nFREERTOS.Tasks01=defaultTask,24,{stack},StartDefaultTask,Default,NULL,Dynamic,NULL,NULL\n"
    p = tmp_path / "rtos.ioc"
    p.write_text(text)
    return ioc.parse(p)


def test_freertos_is_detected_and_small_default_stack_warned(tmp_path):
    i = rtos_ioc(tmp_path, 128)
    assert i.freertos and i.default_task == ("StartDefaultTask", 128)
    assert "#define VR_IOC_FREERTOS 1" in ioc.render_ioc_h(i)
    assert any("128-word stack" in w for w in i.warnings)
    assert not any("stack" in w for w in rtos_ioc(tmp_path, 1024).warnings)
    assert "#define VR_IOC_FREERTOS 0" in ioc.render_ioc_h(ioc.parse(FIXTURE))


def test_freertos_call_goes_into_the_default_task_not_before_the_kernel():
    once, notes = ioc.patch_main(RTOS_MAIN_C, "StartDefaultTask")
    assert once.index(ioc.CALL) > once.index("USER CODE BEGIN 5")      # inside the task
    assert once.index(ioc.CALL) < once.index("for(;;)")                # before CubeMX's idle loop
    assert ioc.CALL not in once[: once.index("osKernelStart")]         # not before the kernel starts
    assert ioc.patch_main(once, "StartDefaultTask") == (once, [])      # idempotent


def test_freertos_tasks_in_freertos_c(tmp_path):
    src = "/* USER CODE BEGIN FunctionPrototypes */\n/* USER CODE END FunctionPrototypes */\n" \
          "void StartDefaultTask(void *argument)\n{\n  /* USER CODE BEGIN StartDefaultTask */\n" \
          "  for(;;) { osDelay(1); }\n  /* USER CODE END StartDefaultTask */\n}\n"
    out, notes = ioc.patch_main(src, "StartDefaultTask", "freertos.c")
    assert ioc.PROTO in out and ioc.CALL in out and len(notes) == 2


ADC_IOC = """Mcu.Family=STM32G0
Mcu.UserName=STM32G071RBTx
Mcu.IP0=ADC1
Mcu.IP1=DMA
PA0.Signal=ADC1_IN0
PA0.GPIO_Label=VBAT
PA4.Signal=ADC1_IN4
PB0.Signal=ADCx_IN8
"""


def test_adc_pins_owner_and_tables(tmp_path):
    f = tmp_path / "a.ioc"
    f.write_text(ADC_IOC)
    i = ioc.parse(f)
    a = i.adcs[1]
    assert [(p.name, ch) for p, ch in a.pins] == [("PA0", 0), ("PA4", 4), ("PB0", 8)]   # ADCx resolved to ADC1
    assert a.owner == ""
    h, _ = ioc.render_pins_h(i)
    assert "constexpr vr::PinId VBAT = 0 * 16 + 0;" in h and "(vr::AnalogIn)" in h
    c = ioc.render_ioc_c(i, None)
    assert "[1] = &hadc1" in c and "{0, 1, 0}, {4, 1, 4}, {16, 1, 8}" in c and "vr_ioc_adc_pin_count = 3;" in c
    assert "#define VR_IOC_ADC_FREE_MASK 0x2u" in ioc.render_ioc_h(i)


@pytest.mark.parametrize("extra, why", [
    ("ADC1.ContinuousConvMode=ENABLE\n", "continuous conversion"),
    ("ADC1.ScanConvMode=ADC_SCAN_ENABLE\n", "scan mode"),
    ("ADC1.NbrOfConversion=3\n", "3 regular conversions"),
    ("Dma.Request0=ADC1\n", "DMA"),
])
def test_adc_owned_by_user_code(tmp_path, extra, why):
    f = tmp_path / "a.ioc"
    f.write_text(ADC_IOC + extra + "ADC1.ScanConvMode=ADC_SCAN_DISABLE\n" * (why != "scan mode"))
    i = ioc.parse(f)
    assert i.adcs[1].owner == why
    assert "#define VR_IOC_ADC_FREE_MASK 0x0u" in ioc.render_ioc_h(i)
    h, _ = ioc.render_pins_h(i)
    assert f"ADC1: {why} in user code, not for vr::AnalogIn" in h


def test_single_adc_part_uses_hadc(tmp_path):
    f = tmp_path / "l1.ioc"
    f.write_text("Mcu.Family=STM32L1\nMcu.IP0=ADC\nPA1.Signal=ADC_IN1\nPA1.GPIO_Label=POT\n")
    i = ioc.parse(f)
    assert i.adcs[1].handle == "hadc" and "[1] = &hadc" in ioc.render_ioc_c(i, None)


TIM_IOC = """Mcu.Family=STM32L4
RCC.APB1TimFreq_Value=80000000
RCC.APB2TimFreq_Value=40000000
PA0.GPIO_Label=FAN
PA0.Signal=S_TIM2_CH1
SH.S_TIM2_CH1.0=TIM2_CH1,PWM Generation1 CH1
TIM2.Channel-PWM\\ Generation1\\ CH1=TIM_CHANNEL_1
PA8.GPIO_Label=KNOB_A
PA8.Signal=S_TIM1_CH1
PA9.GPIO_Label=KNOB_B
PA9.Signal=S_TIM1_CH2
SH.S_TIM1_CH1.0=TIM1_CH1,Encoder_Interface
SH.S_TIM1_CH2.0=TIM1_CH2,Encoder_Interface
TIM1.EncoderMode=TIM_ENCODERMODE_TI12
PB6.GPIO_Label=ECHO
PB6.Signal=S_TIM4_CH1
SH.S_TIM4_CH1.0=TIM4_CH1,Input_Capture1_from_TI1
"""


def test_timer_pwm_and_encoder_channels(tmp_path):
    f = tmp_path / "t.ioc"
    f.write_text(TIM_IOC)
    i = ioc.parse(f)
    assert sorted(i.tims) == [1, 2]                                     # TIM4 input capture stays with user code
    assert [(p.name, ch) for p, ch in i.tims[2].pwm] == [("PA0", 1)] and i.tims[2].clock == 80000000   # APB1
    assert [(p.name, ch) for p, ch in i.tims[1].encoder] == [("PA8", 1), ("PA9", 2)] and i.tims[1].clock == 40000000
    h, _ = ioc.render_pins_h(i)
    assert "// PA0 TIM2_CH1 PWM (vr::Pwm)" in h and "// PA8 TIM1_CH1 encoder (vr::Encoder)" in h
    assert "ECHO" not in h
    c = ioc.render_ioc_c(i, None)
    assert "[1] = &htim1, [2] = &htim2" in c and "[1] = 40000000ul, [2] = 80000000ul" in c
    assert "{0, 2, 1, 1}, {8, 1, 1, 2}, {9, 1, 2, 2}" in c and "vr_ioc_tim_pin_count = 3;" in c
    assert "#define VR_IOC_TIM_MAX 3" in ioc.render_ioc_h(i)


def test_single_apb_part_and_no_timers(tmp_path):
    f = tmp_path / "g0.ioc"
    f.write_text("Mcu.Family=STM32G0\nRCC.APBTimFreq_Value=64000000\nPA6.Signal=S_TIM3_CH1\n"
                 "SH.S_TIM3_CH1.0=TIM3_CH1,PWM Generation1 CH1\n")
    assert ioc.parse(f).tims[3].clock == 64000000
    f.write_text("Mcu.Family=STM32G0\n")
    i = ioc.parse(f)
    assert i.tims == {} and "vr_ioc_tim_pins[] = {{0xFF, 0, 0, 0}}" in ioc.render_ioc_c(i, None)
