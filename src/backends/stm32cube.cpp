#if defined(USE_HAL_DRIVER) && !defined(VR_MODE_IOC)
#include "verino.h"
#include "stm32f4xx_hal.h"

extern "C" void SysTick_Handler(void) { HAL_IncTick(); }

namespace verino {
namespace {
GPIO_TypeDef* port(PinId id) { return reinterpret_cast<GPIO_TypeDef*>(GPIOA_BASE + (id >> 4) * 0x400u); }
uint16_t mask(PinId id) { return uint16_t(1u << (id & 15)); }
void clock_on(PinId id) { RCC->AHB1ENR |= 1u << (id >> 4); (void)RCC->AHB1ENR; }

I2C_HandleTypeDef g_i2c1;
UART_HandleTypeDef g_uart1;
bool g_uart_ready = false;

struct Isr { Pin::Callback cb; void* ctx; };
Isr g_isr[16];

void uart_write(const char* s, size_t n) {
  if (!g_uart_ready) {
    __HAL_RCC_USART1_CLK_ENABLE(); __HAL_RCC_GPIOA_CLK_ENABLE();
    GPIO_InitTypeDef g{}; g.Pin = GPIO_PIN_9 | GPIO_PIN_10; g.Mode = GPIO_MODE_AF_PP; g.Pull = GPIO_PULLUP;
    g.Speed = GPIO_SPEED_FREQ_VERY_HIGH; g.Alternate = GPIO_AF7_USART1; HAL_GPIO_Init(GPIOA, &g);
    g_uart1.Instance = USART1; g_uart1.Init.BaudRate = 115200; g_uart1.Init.WordLength = UART_WORDLENGTH_8B;
    g_uart1.Init.StopBits = UART_STOPBITS_1; g_uart1.Init.Parity = UART_PARITY_NONE; g_uart1.Init.Mode = UART_MODE_TX_RX;
    HAL_UART_Init(&g_uart1); g_uart_ready = true;
  }
  HAL_UART_Transmit(&g_uart1, (uint8_t*)s, uint16_t(n), 100);
}
void vlog(const char* tag, const char* fmt, va_list ap) {
  char buf[128];
  size_t n = format(buf, sizeof buf, "[%s] ", tag);
  n += vformat(buf + n, sizeof buf - n - 2, fmt, ap);
  if (n > sizeof buf - 3) n = sizeof buf - 3;
  buf[n++] = '\r'; buf[n++] = '\n';
  uart_write(buf, n);
}
}  // namespace

uint32_t millis() { return HAL_GetTick(); }
uint32_t micros() {
  uint32_t ms = HAL_GetTick(), load = SysTick->LOAD + 1, val = SysTick->VAL;
  return ms * 1000u + (load - val) / (load / 1000u);
}
void delay_ms(uint32_t ms) { HAL_Delay(ms); }
void delay_us(uint32_t us) { uint32_t s = micros(); while (micros() - s < us) {} }

bool Pin::begin() {
  clock_on(id_);
  GPIO_InitTypeDef g{}; g.Pin = mask(id_);
  g.Mode = mode_ == Output ? GPIO_MODE_OUTPUT_PP : GPIO_MODE_INPUT;
  g.Pull = mode_ == InputPullup ? GPIO_PULLUP : mode_ == InputPulldown ? GPIO_PULLDOWN : GPIO_NOPULL;
  HAL_GPIO_Init(port(id_), &g);
  return true;
}
void Pin::high() { port(id_)->BSRR = mask(id_); }
void Pin::low() { port(id_)->BSRR = uint32_t(mask(id_)) << 16; }
void Pin::toggle() { port(id_)->ODR ^= mask(id_); }
bool Pin::read() const { return port(id_)->IDR & mask(id_); }
void Pin::on_falling(Callback cb, void* ctx) { attach(cb, ctx, 0); }
void Pin::on_rising(Callback cb, void* ctx) { attach(cb, ctx, 1); }
void Pin::attach(Callback cb, void* ctx, uint8_t edge) {
  uint8_t n = id_ & 15;
  g_isr[n] = {cb, ctx};
  GPIO_InitTypeDef g{}; g.Pin = mask(id_); g.Mode = edge ? GPIO_MODE_IT_RISING : GPIO_MODE_IT_FALLING;
  g.Pull = mode_ == InputPullup ? GPIO_PULLUP : GPIO_NOPULL;
  __HAL_RCC_SYSCFG_CLK_ENABLE(); HAL_GPIO_Init(port(id_), &g);
  IRQn_Type irq = n < 5 ? IRQn_Type(EXTI0_IRQn + n) : n < 10 ? EXTI9_5_IRQn : EXTI15_10_IRQn;
  HAL_NVIC_SetPriority(irq, 5, 0); HAL_NVIC_EnableIRQ(irq);
}

Err I2c::begin() {
  __HAL_RCC_GPIOB_CLK_ENABLE(); __HAL_RCC_I2C1_CLK_ENABLE();
  GPIO_InitTypeDef g{}; g.Pin = GPIO_PIN_6 | GPIO_PIN_7; g.Mode = GPIO_MODE_AF_OD; g.Pull = GPIO_PULLUP;
  g.Speed = GPIO_SPEED_FREQ_VERY_HIGH; g.Alternate = GPIO_AF4_I2C1; HAL_GPIO_Init(GPIOB, &g);
  g_i2c1.Instance = I2C1; g_i2c1.Init.ClockSpeed = hz_; g_i2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  g_i2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  return HAL_I2C_Init(&g_i2c1) == HAL_OK ? Err::Ok : Err::Invalid;
}
static Err map(HAL_StatusTypeDef s) {
  return s == HAL_OK ? Err::Ok : s == HAL_TIMEOUT ? Err::Timeout : s == HAL_BUSY ? Err::Busy : Err::Nack;
}
Err I2c::write(uint8_t addr, const uint8_t* d, size_t n) {
  return map(HAL_I2C_Master_Transmit(&g_i2c1, uint16_t(addr << 1), const_cast<uint8_t*>(d), uint16_t(n), 50));
}
Err I2c::write_read(uint8_t addr, const uint8_t* w, size_t wn, uint8_t* r, size_t rn) {
  if (wn == 1) return map(HAL_I2C_Mem_Read(&g_i2c1, uint16_t(addr << 1), w[0], I2C_MEMADD_SIZE_8BIT, r, uint16_t(rn), 50));
  Err e = write(addr, w, wn); if (e != Err::Ok) return e;
  return map(HAL_I2C_Master_Receive(&g_i2c1, uint16_t(addr << 1), r, uint16_t(rn), 50));
}

namespace log {
void info(const char* f, ...) { va_list ap; va_start(ap, f); vlog("I", f, ap); va_end(ap); }
void error(const char* f, ...) { va_list ap; va_start(ap, f); vlog("E", f, ap); va_end(ap); }
void fatal(const char* f, ...) { va_list ap; va_start(ap, f); vlog("F", f, ap); va_end(ap); for (;;) {} }
}  // namespace log

namespace detail {
void system_init() {
  HAL_Init();
  RCC_OscInitTypeDef o{}; RCC_ClkInitTypeDef c{};
  __HAL_RCC_PWR_CLK_ENABLE(); __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
  o.OscillatorType = RCC_OSCILLATORTYPE_HSE; o.HSEState = RCC_HSE_ON; o.PLL.PLLState = RCC_PLL_ON;
  o.PLL.PLLSource = RCC_PLLSOURCE_HSE; o.PLL.PLLM = 25; o.PLL.PLLN = 200; o.PLL.PLLP = RCC_PLLP_DIV2; o.PLL.PLLQ = 4;
  HAL_RCC_OscConfig(&o);
  c.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  c.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK; c.AHBCLKDivider = RCC_SYSCLK_DIV1;
  c.APB1CLKDivider = RCC_HCLK_DIV2; c.APB2CLKDivider = RCC_HCLK_DIV1;
  HAL_RCC_ClockConfig(&c, FLASH_LATENCY_3);
}
}  // namespace detail
}  // namespace verino

static void exti(uint8_t n) {
  if (__HAL_GPIO_EXTI_GET_IT(1u << n)) {
    __HAL_GPIO_EXTI_CLEAR_IT(1u << n);
    if (verino::g_isr[n].cb) verino::g_isr[n].cb(verino::g_isr[n].ctx);
  }
}
extern "C" {
void EXTI0_IRQHandler(void) { exti(0); }
void EXTI1_IRQHandler(void) { exti(1); }
void EXTI2_IRQHandler(void) { exti(2); }
void EXTI3_IRQHandler(void) { exti(3); }
void EXTI4_IRQHandler(void) { exti(4); }
void EXTI9_5_IRQHandler(void) { for (uint8_t n = 5; n <= 9; ++n) exti(n); }
void EXTI15_10_IRQHandler(void) { for (uint8_t n = 10; n <= 15; ++n) exti(n); }
}
#endif
