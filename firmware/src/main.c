/*
 * main.c
 *
 * 시스템: 아날로그 입력(PA0) -> ADC1 (TIM3 TRGO로 1 kHz 트리거) -> DMA1 Ch1(순환 버퍼)
 *         -> 50 ms 평균 -> TIM1 CH1 PWM(20 kHz, PA8) 듀티 갱신 -> USART2(115200 8N1)로 상태 출력
 *
 * 후보 장치
 *   GPIO : PC13 버튼(EXTI)으로 모드 전환, PA5 LED 상태 표시, PA6 샘플링 시점 토글
 *   DMA  : ADC 결과를 CPU 개입 없이 메모리 순환 버퍼로 전송 (반/완료 인터럽트)
 *   IWDG : DMA 데이터가 계속 들어올 때만 리프레시 -> 파이프라인 정지 시 약 1 s 후 리셋
 *
 * UART 명령: 'm' 모드 전환, 's' 상태 1회 출력, 'h' 일부러 멈춤(IWDG 리셋 시연)
 *
 * CubeMX 규칙과 같게 사용자 코드는 USER CODE BEGIN ~ END 안에 둔다.
 */
#include "main.h"
#include <stdio.h>
#include <string.h>

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef  hadc1;
DMA_HandleTypeDef  hdma_adc1;
TIM_HandleTypeDef  htim1;
TIM_HandleTypeDef  htim3;
UART_HandleTypeDef huart2;
IWDG_HandleTypeDef hiwdg;

/* USER CODE BEGIN PV */
typedef enum { MODE_FOLLOW = 0, MODE_FIXED50 = 1 } run_mode_t;

static uint16_t adc_buf[ADC_BUF_LEN];          /* DMA 순환 버퍼                  */
static volatile int8_t   ready_half = -1;       /* 0: 앞 절반, 1: 뒤 절반 준비됨  */
static volatile uint32_t block_count = 0;       /* DMA 반/완료 콜백 횟수          */
static volatile run_mode_t mode = MODE_FOLLOW;
static volatile uint8_t  hang_request = 0;      /* 'h' 명령: IWDG 시연용 정지     */
static volatile uint8_t  status_request = 0;
static volatile uint32_t last_btn_tick = 0;
static uint8_t  rx_byte;
static uint16_t last_avg = 0;
static uint32_t last_ccr = 0;
/* USER CODE END PV */

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_ADC1_Init(void);
static void MX_TIM1_Init(void);
static void MX_TIM3_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_IWDG_Init(void);

/* USER CODE BEGIN PFP */
static void uart_print(const char *s);
static void print_status(void);
static void report_reset_cause(void);
/* USER CODE END PFP */

int main(void)
{
  HAL_Init();
  SystemClock_Config();

  MX_GPIO_Init();
  MX_DMA_Init();
  MX_USART2_UART_Init();
  MX_ADC1_Init();
  MX_TIM1_Init();
  MX_TIM3_Init();

  /* USER CODE BEGIN 2 */
  report_reset_cause();   /* 이전 리셋이 IWDG 때문이었는지 출력 (RCC_CSR 확인 후 클리어) */

  uart_print("\r\n[BOOT] ADC 1kHz(TIM3 TRGO)+DMA -> PWM 20kHz(TIM1 CH1) -> USART2 115200 8N1\r\n");
  uart_print("[BOOT] cmd: m=mode toggle, s=status, h=hang(IWDG test)\r\n");

  /* ADC 보정 후 DMA 순환 전송 시작 (외부 트리거 대기 상태) */
  if (HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK) Error_Handler();
  if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_buf, ADC_BUF_LEN) != HAL_OK) Error_Handler();

  /* PWM 시작: TIM1은 고급 타이머라 BDTR.MOE=1 이 필요. HAL_TIM_PWM_Start가 MOE를 켠다 */
  if (HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1) != HAL_OK) Error_Handler();

  /* TIM3 시작: 업데이트마다 TRGO -> ADC 변환 시작, 업데이트 인터럽트로 PA6 토글 */
  if (HAL_TIM_Base_Start_IT(&htim3) != HAL_OK) Error_Handler();

  /* UART 1바이트 수신 인터럽트 */
  HAL_UART_Receive_IT(&huart2, &rx_byte, 1);

  /* IWDG는 마지막에 시작 (시작하면 끌 수 없음) */
  MX_IWDG_Init();

  uint32_t seen_blocks = 0;
  uint32_t print_div = 0;
  /* USER CODE END 2 */

  while (1)
  {
    /* USER CODE BEGIN 3 */
    if (hang_request) {
      uart_print("[IWDG] hang requested: refresh stopped, reset in ~1 s\r\n");
        uart_print("[IWDG] hang requested: refresh stopped, reset in ~1 s\r\n");
      __disable_irq();   /* 인터럽트(TIM3 마커 토글)까지 멈춰야 정지 시점이 PA6에 보인다 */
      while (1) { /* 일부러 멈춤 -> IWDG 리셋 */ }
      while (1) { /* 일부러 멈춤 -> IWDG 리셋 */ }
    }

    int8_t h = ready_half;
    if (h >= 0) {
      ready_half = -1;
      const uint16_t *p = &adc_buf[(uint32_t)h * ADC_HALF_LEN];
      uint32_t sum = 0;
      for (uint32_t i = 0; i < ADC_HALF_LEN; i++) sum += p[i];
      last_avg = (uint16_t)(sum / ADC_HALF_LEN);

      /* 듀티 결정: CCR = avg * (ARR+1) / 4096  (0 ~ 3599) */
      if (mode == MODE_FOLLOW) {
        last_ccr = ((uint32_t)last_avg * (TIM1_ARR + 1U)) / 4096U;
      } else {
        last_ccr = (TIM1_ARR + 1U) / 2U;                 /* 50 % = 1800 */
      }
      __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, last_ccr);

      /* LED: FOLLOW 모드는 100 ms마다 토글(점멸), FIXED50 모드는 켜짐 유지 */
      if (mode == MODE_FOLLOW) {
        if (h == 1) HAL_GPIO_TogglePin(LED_PORT, LED_PIN);
      } else {
        HAL_GPIO_WritePin(LED_PORT, LED_PIN, GPIO_PIN_SET);
      }

      /* 100 ms(반 버퍼 2개)마다 UART 출력 */
      if (++print_div >= 2U) { print_div = 0; print_status(); }
    }

    if (status_request) { status_request = 0; print_status(); }

    /* IWDG: DMA 블록이 새로 들어왔을 때만 리프레시 -> ADC/DMA/TIM3 중 하나라도 멈추면 리셋 */
    uint32_t bc = block_count;
    if (bc != seen_blocks) {
      seen_blocks = bc;
      HAL_IWDG_Refresh(&hiwdg);
    }
    /* USER CODE END 3 */
  }
}

/* USER CODE BEGIN 4 */
static void uart_print(const char *s)
{
  HAL_UART_Transmit(&huart2, (uint8_t *)s, (uint16_t)strlen(s), 50);
}

static void print_status(void)
{
  char line[96];
  uint32_t mv      = ((uint32_t)last_avg * 3300U) / 4095U;
  uint32_t duty_x10 = (last_ccr * 1000U) / (TIM1_ARR + 1U);   /* 0.1 % 단위 */
  snprintf(line, sizeof line,
           "t=%lu ms adc=%u (%lu mV) ccr=%lu duty=%lu.%lu%% mode=%s\r\n",
           (unsigned long)HAL_GetTick(), (unsigned)last_avg, (unsigned long)mv,
           (unsigned long)last_ccr, (unsigned long)(duty_x10 / 10U),
           (unsigned long)(duty_x10 % 10U),
           (mode == MODE_FOLLOW) ? "FOLLOW" : "FIXED50");
  uart_print(line);
}

static void report_reset_cause(void)
{
  if (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST)) {
    uart_print("\r\n[RESET] cause = IWDG (watchdog timeout)\r\n");
    /* IWDG 리셋 직후임을 LED 빠른 점멸 3회로도 표시 */
    for (int i = 0; i < 6; i++) { HAL_GPIO_TogglePin(LED_PORT, LED_PIN); HAL_Delay(50); }
  } else if (__HAL_RCC_GET_FLAG(RCC_FLAG_PINRST)) {
    uart_print("\r\n[RESET] cause = NRST pin / power-on\r\n");
  }
  __HAL_RCC_CLEAR_RESET_FLAGS();
}

/* DMA 반 전송 완료: adc_buf[0..49] 준비 */
void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)
{
  if (hadc->Instance == ADC1) { ready_half = 0; block_count++; }
}

/* DMA 전송 완료: adc_buf[50..99] 준비 */
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
  if (hadc->Instance == ADC1) { ready_half = 1; block_count++; }
}

/* TIM3 업데이트(= ADC 트리거 시점)마다 PA6 토글 -> AD2로 보면 500 Hz 구형파(주기 2 ms = 샘플 2개) */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM3) {
    HAL_GPIO_TogglePin(SAMPLE_MARK_PORT, SAMPLE_MARK_PIN);
  }
}

/* PC13 버튼: 모드 전환 (200 ms 디바운스) */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == BTN_PIN) {
    uint32_t now = HAL_GetTick();
    if (now - last_btn_tick > 200U) {
      last_btn_tick = now;
      mode = (mode == MODE_FOLLOW) ? MODE_FIXED50 : MODE_FOLLOW;
      status_request = 1;
    }
  }
}

/* UART 1바이트 수신 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART2) {
    switch (rx_byte) {
      case 'm': case 'M': mode = (mode == MODE_FOLLOW) ? MODE_FIXED50 : MODE_FOLLOW; status_request = 1; break;
      case 's': case 'S': status_request = 1; break;
      case 'h': case 'H': hang_request = 1; break;
      default: break;
    }
    HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART2) {
    HAL_UART_Receive_IT(&huart2, &rx_byte, 1);   /* 오버런 등 오류 후 수신 재개 */
  }
}
/* USER CODE END 4 */

/* ---------------------------------------------------------------------------
 * 클럭: HSE 8 MHz -> PLL x9 = SYSCLK 72 MHz, AHB 72, APB1 36 (/2), APB2 72, ADC 12 (/6)
 *  - Nucleo-F103RB: HSE는 ST-LINK의 MCO 8 MHz를 받으므로 BYPASS 모드
 *  - Proteus C8   : 크리스털 모드(HSE_ON)
 * ------------------------------------------------------------------------- */
static void SystemClock_Config(void)
{
  RCC_OscInitTypeDef osc = {0};
  RCC_ClkInitTypeDef clk = {0};
  RCC_PeriphCLKInitTypeDef pclk = {0};

  osc.OscillatorType = RCC_OSCILLATORTYPE_HSE | RCC_OSCILLATORTYPE_LSI;
#if defined(BOARD_NUCLEO)
  osc.HSEState       = RCC_HSE_BYPASS;
#else
  osc.HSEState       = RCC_HSE_ON;
#endif
  osc.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  osc.LSIState       = RCC_LSI_ON;                 /* IWDG 클럭 */
  osc.PLL.PLLState   = RCC_PLL_ON;
  osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
  osc.PLL.PLLMUL     = RCC_PLL_MUL9;               /* 8 MHz x 9 = 72 MHz */
  if (HAL_RCC_OscConfig(&osc) != HAL_OK) Error_Handler();

  clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
  clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;            /* HCLK 72 MHz  */
  clk.APB1CLKDivider = RCC_HCLK_DIV2;              /* PCLK1 36 MHz (최대 36) -> TIM2~4 클럭은 x2 = 72 MHz */
  clk.APB2CLKDivider = RCC_HCLK_DIV1;              /* PCLK2 72 MHz -> TIM1 72 MHz */
  if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK) Error_Handler();

  pclk.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  pclk.AdcClockSelection    = RCC_ADCPCLK2_DIV6;   /* 72/6 = 12 MHz (최대 14 MHz) */
  if (HAL_RCCEx_PeriphCLKConfig(&pclk) != HAL_OK) Error_Handler();
}

static void MX_ADC1_Init(void)
{
  ADC_ChannelConfTypeDef s = {0};

  hadc1.Instance                   = ADC1;
  hadc1.Init.ScanConvMode          = ADC_SCAN_DISABLE;
  hadc1.Init.ContinuousConvMode    = DISABLE;                  /* 트리거 1회당 변환 1회 */
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv      = ADC_EXTERNALTRIGCONV_T3_TRGO;
  hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion       = 1;
  if (HAL_ADC_Init(&hadc1) != HAL_OK) Error_Handler();

  s.Channel      = ADC_CHANNEL_0;                              /* PA0 */
  s.Rank         = ADC_REGULAR_RANK_1;
  s.SamplingTime = ADC_SAMPLETIME_55CYCLES_5;                  /* (55.5+12.5)/12 MHz = 5.67 us */
  if (HAL_ADC_ConfigChannel(&hadc1, &s) != HAL_OK) Error_Handler();
}

static void MX_TIM1_Init(void)
{
  TIM_OC_InitTypeDef oc = {0};
  TIM_BreakDeadTimeConfigTypeDef bd = {0};

  htim1.Instance               = TIM1;
  htim1.Init.Prescaler         = TIM1_PSC;
  htim1.Init.CounterMode       = TIM_COUNTERMODE_UP;
  htim1.Init.Period            = TIM1_ARR;
  htim1.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
  htim1.Init.RepetitionCounter = 0;
  htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
  if (HAL_TIM_PWM_Init(&htim1) != HAL_OK) Error_Handler();

  oc.OCMode       = TIM_OCMODE_PWM1;
  oc.Pulse        = 0;
  oc.OCPolarity   = TIM_OCPOLARITY_HIGH;
  oc.OCNPolarity  = TIM_OCNPOLARITY_HIGH;
  oc.OCFastMode   = TIM_OCFAST_DISABLE;
  oc.OCIdleState  = TIM_OCIDLESTATE_RESET;
  oc.OCNIdleState = TIM_OCNIDLESTATE_RESET;
  if (HAL_TIM_PWM_ConfigChannel(&htim1, &oc, TIM_CHANNEL_1) != HAL_OK) Error_Handler();

  bd.OffStateRunMode  = TIM_OSSR_DISABLE;
  bd.OffStateIDLEMode = TIM_OSSI_DISABLE;
  bd.LockLevel        = TIM_LOCKLEVEL_OFF;
  bd.DeadTime         = 0;
  bd.BreakState       = TIM_BREAK_DISABLE;
  bd.BreakPolarity    = TIM_BREAKPOLARITY_HIGH;
  bd.AutomaticOutput  = TIM_AUTOMATICOUTPUT_DISABLE;
  if (HAL_TIMEx_ConfigBreakDeadTime(&htim1, &bd) != HAL_OK) Error_Handler();

  HAL_TIM_MspPostInit(&htim1);
}

static void MX_TIM3_Init(void)
{
  TIM_ClockConfigTypeDef  ck = {0};
  TIM_MasterConfigTypeDef ms = {0};

  htim3.Instance               = TIM3;
  htim3.Init.Prescaler         = TIM3_PSC;
  htim3.Init.CounterMode       = TIM_COUNTERMODE_UP;
  htim3.Init.Period            = TIM3_ARR;
  htim3.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
  if (HAL_TIM_Base_Init(&htim3) != HAL_OK) Error_Handler();

  ck.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim3, &ck) != HAL_OK) Error_Handler();

  ms.MasterOutputTrigger = TIM_TRGO_UPDATE;                    /* 업데이트 이벤트 -> TRGO -> ADC */
  ms.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &ms) != HAL_OK) Error_Handler();
}

static void MX_USART2_UART_Init(void)
{
  huart2.Instance          = USART2;
  huart2.Init.BaudRate     = 115200;
  huart2.Init.WordLength   = UART_WORDLENGTH_8B;
  huart2.Init.StopBits     = UART_STOPBITS_1;
  huart2.Init.Parity       = UART_PARITY_NONE;
  huart2.Init.Mode         = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK) Error_Handler();
}

static void MX_IWDG_Init(void)
{
  hiwdg.Instance       = IWDG;
  hiwdg.Init.Prescaler = IWDG_PSC;      /* LSI 40 kHz / 32 = 1.25 kHz */
  hiwdg.Init.Reload    = IWDG_RLR;      /* (1249+1) / 1.25 kHz = 1.0 s */
  if (HAL_IWDG_Init(&hiwdg) != HAL_OK) Error_Handler();
}

static void MX_DMA_Init(void)
{
  __HAL_RCC_DMA1_CLK_ENABLE();
  HAL_NVIC_SetPriority(DMA1_Channel1_IRQn, 1, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel1_IRQn);
}

static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef g = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_AFIO_CLK_ENABLE();

  HAL_GPIO_WritePin(GPIOA, LED_PIN | SAMPLE_MARK_PIN, GPIO_PIN_RESET);

  /* PA5 LED, PA6 샘플링 마커: 출력 */
  g.Pin   = LED_PIN | SAMPLE_MARK_PIN;
  g.Mode  = GPIO_MODE_OUTPUT_PP;
  g.Pull  = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOA, &g);

  /* PC13 버튼: 하강 에지 인터럽트 (Nucleo에는 외부 풀업이 있음, 내부 풀업도 켬) */
  g.Pin  = BTN_PIN;
  g.Mode = GPIO_MODE_IT_FALLING;
  g.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(BTN_PORT, &g);

  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 3, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}

void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  __disable_irq();
  /* LED 빠른 점멸로 오류 표시. IWDG가 이미 켜져 있으면 결국 리셋된다 */
  __HAL_RCC_GPIOA_CLK_ENABLE();
  GPIOA->CRL = (GPIOA->CRL & ~(0xFU << 20)) | (0x3U << 20);   /* PA5 출력 */
  while (1) {
    GPIOA->ODR ^= LED_PIN;
    for (volatile uint32_t i = 0; i < 200000; i++) { }
  }
  /* USER CODE END Error_Handler_Debug */
}
