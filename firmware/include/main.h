/* main.h - ADC(1 kHz, DMA) -> PWM(20 kHz) -> UART2 시스템 공용 정의 */
#ifndef MAIN_H
#define MAIN_H

#include "stm32f1xx_hal.h"

/* USER CODE BEGIN Defines */
/* ---- 핀 배치 (Nucleo-F103RB / Proteus STM32F103C8 공통, 모두 C8에도 있는 핀) ---- */
#define LED_PIN          GPIO_PIN_5   /* PA5 : Nucleo LD2, 상태 LED            */
#define LED_PORT         GPIOA
#define SAMPLE_MARK_PIN  GPIO_PIN_6   /* PA6 : 샘플링 시점마다 토글 (AD2 측정용) */
#define SAMPLE_MARK_PORT GPIOA
#define BTN_PIN          GPIO_PIN_13  /* PC13: Nucleo B1(USER), 누르면 LOW      */
#define BTN_PORT         GPIOC
/* PA0 = ADC1_IN0, PA8 = TIM1_CH1(PWM), PA2/PA3 = USART2 TX/RX */

/* ---- 설정값 (계산 근거는 docs/calculations.md) ---- */
#define TIM1_PSC        0U      /* 72 MHz / 1               */
#define TIM1_ARR        3599U   /* 72 MHz / 3600 = 20 kHz   */
#define TIM3_PSC        71U     /* 72 MHz / 72  = 1 MHz     */
#define TIM3_ARR        999U    /* 1 MHz / 1000 = 1 kHz     */
#define IWDG_PSC        IWDG_PRESCALER_32
#define IWDG_RLR        1249U   /* 40 kHz/32 = 1.25 kHz, 1250 count = 1.0 s */

#define ADC_BUF_LEN     100U    /* 1 kHz x 100 = 100 ms (반 버퍼 50 ms)     */
#define ADC_HALF_LEN    (ADC_BUF_LEN / 2U)
/* USER CODE END Defines */

void Error_Handler(void);
void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim);

#endif
