/* USER CODE BEGIN Header */
/* Weather station, CubeMX + HAL + Bosch BME280 API + stm32-ssd1306 */
/* USER CODE END Header */
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include "bme280.h"
#include "ssd1306.h"
#include "ssd1306_fonts.h"
/* USER CODE END Includes */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;
UART_HandleTypeDef huart1;

/* USER CODE BEGIN PV */
static struct bme280_dev bme;
static struct bme280_settings bme_settings;
static uint8_t bme_addr = BME280_I2C_ADDR_PRIM;
static volatile uint8_t btn_pressed = 0;
static uint8_t page = 0;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_I2C1_Init(void);
static void MX_USART1_UART_Init(void);
/* USER CODE BEGIN PFP */
static BME280_INTF_RET_TYPE bme_i2c_read(uint8_t reg, uint8_t *data, uint32_t len, void *intf);
static BME280_INTF_RET_TYPE bme_i2c_write(uint8_t reg, const uint8_t *data, uint32_t len, void *intf);
static void bme_delay_us(uint32_t period, void *intf);
static int8_t bme_setup(void);
/* USER CODE END PFP */

/* USER CODE BEGIN 0 */
int _write(int file, char *ptr, int len) {
  (void)file;
  HAL_UART_Transmit(&huart1, (uint8_t *)ptr, (uint16_t)len, HAL_MAX_DELAY);
  return len;
}

static BME280_INTF_RET_TYPE bme_i2c_read(uint8_t reg, uint8_t *data, uint32_t len, void *intf) {
  uint8_t addr = *(uint8_t *)intf;
  if (HAL_I2C_Mem_Read(&hi2c1, (uint16_t)(addr << 1), reg, I2C_MEMADD_SIZE_8BIT, data, (uint16_t)len, 50) != HAL_OK)
    return BME280_E_COMM_FAIL;
  return BME280_OK;
}

static BME280_INTF_RET_TYPE bme_i2c_write(uint8_t reg, const uint8_t *data, uint32_t len, void *intf) {
  uint8_t addr = *(uint8_t *)intf;
  if (HAL_I2C_Mem_Write(&hi2c1, (uint16_t)(addr << 1), reg, I2C_MEMADD_SIZE_8BIT, (uint8_t *)data, (uint16_t)len, 50) != HAL_OK)
    return BME280_E_COMM_FAIL;
  return BME280_OK;
}

static void bme_delay_us(uint32_t period, void *intf) {
  (void)intf;
  HAL_Delay(period / 1000 + 1);
}

static int8_t bme_setup(void) {
  int8_t rslt;
  bme.intf = BME280_I2C_INTF;
  bme.intf_ptr = &bme_addr;
  bme.read = bme_i2c_read;
  bme.write = bme_i2c_write;
  bme.delay_us = bme_delay_us;
  rslt = bme280_init(&bme);
  if (rslt != BME280_OK) return rslt;
  rslt = bme280_get_sensor_settings(&bme_settings, &bme);
  if (rslt != BME280_OK) return rslt;
  bme_settings.osr_h = BME280_OVERSAMPLING_1X;
  bme_settings.osr_p = BME280_OVERSAMPLING_1X;
  bme_settings.osr_t = BME280_OVERSAMPLING_1X;
  bme_settings.filter = BME280_FILTER_COEFF_OFF;
  bme_settings.standby_time = BME280_STANDBY_TIME_1000_MS;
  rslt = bme280_set_sensor_settings(BME280_SEL_ALL_SETTINGS, &bme_settings, &bme);
  if (rslt != BME280_OK) return rslt;
  return bme280_set_sensor_mode(BME280_POWERMODE_NORMAL, &bme);
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
  if (GPIO_Pin == BTN_Pin) btn_pressed = 1;
}
/* USER CODE END 0 */

int main(void)
{
  /* USER CODE BEGIN 1 */
  /* USER CODE END 1 */

  HAL_Init();

  /* USER CODE BEGIN Init */
  /* USER CODE END Init */

  SystemClock_Config();

  /* USER CODE BEGIN SysInit */
  /* USER CODE END SysInit */

  MX_GPIO_Init();
  MX_I2C1_Init();
  MX_USART1_UART_Init();
  /* USER CODE BEGIN 2 */
  ssd1306_Init();
  if (bme_setup() != BME280_OK) {
    printf("BME280 not found\r\n");
    Error_Handler();
  }
  uint32_t last_read = 0, last_blink = 0;
  struct bme280_data data;
  char line[32];
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    uint32_t now = HAL_GetTick();
    if (btn_pressed) {
      btn_pressed = 0;
      page ^= 1;
      printf("button: page %u\r\n", page);
    }
    if (now - last_blink >= 500) {
      last_blink = now;
      HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);
    }
    if (now - last_read >= 1000) {
      last_read = now;
      if (bme280_get_sensor_data(BME280_ALL, &data, &bme) != BME280_OK) {
        printf("BME280 read failed\r\n");
        continue;
      }
      double hpa = data.pressure / 100.0;
      printf("T: %.1f C  H: %.0f %%  P: %.1f hPa\r\n", data.temperature, data.humidity, hpa);

      ssd1306_Fill(Black);
      ssd1306_SetCursor(0, 0);
      if (page == 0) {
        snprintf(line, sizeof line, "%.1f C", data.temperature);
        ssd1306_WriteString(line, Font_11x18, White);
        ssd1306_SetCursor(0, 20);
        snprintf(line, sizeof line, "%.0f %%", data.humidity);
        ssd1306_WriteString(line, Font_11x18, White);
      } else {
        snprintf(line, sizeof line, "Basinc: %.1f hPa", hpa);
        ssd1306_WriteString(line, Font_6x8, White);
      }
      ssd1306_UpdateScreen();
    }
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 25;
  RCC_OscInitStruct.PLL.PLLN = 200;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) Error_Handler();
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                              | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK) Error_Handler();
}

static void MX_I2C1_Init(void)
{
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 400000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK) Error_Handler();
}

static void MX_USART1_UART_Init(void)
{
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK) Error_Handler();
}

static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  HAL_GPIO_WritePin(LED_GPIO_Port, LED_Pin, GPIO_PIN_RESET);

  GPIO_InitStruct.Pin = LED_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(LED_GPIO_Port, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = BTN_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(BTN_GPIO_Port, &GPIO_InitStruct);

  HAL_NVIC_SetPriority(EXTI0_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI0_IRQn);
}

/* USER CODE BEGIN 4 */
/* USER CODE END 4 */

void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
