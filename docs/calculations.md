# 계산 근거 (보고서 3장용)

모든 항목은 **식 → 대입 → 결과 → 사용한 레지스터/설정값** 순서로 쓴다.

## 0. 클럭 트리

| 항목 | 식 | 대입 | 결과 | 설정값 |
|---|---|---|---|---|
| SYSCLK | f_HSE × PLLMUL | 8 MHz × 9 | **72 MHz** | `RCC_PLL_MUL9`, `RCC_PLLSOURCE_HSE` |
| HCLK (AHB) | SYSCLK / AHB_PSC | 72 / 1 | 72 MHz | `RCC_SYSCLK_DIV1` |
| PCLK1 (APB1) | HCLK / APB1_PSC | 72 / 2 | **36 MHz** | `RCC_HCLK_DIV2` (APB1 최대 36 MHz) |
| PCLK2 (APB2) | HCLK / APB2_PSC | 72 / 1 | **72 MHz** | `RCC_HCLK_DIV1` |
| TIM2~4 클럭 | APB1_PSC ≠ 1 이면 PCLK1 × 2 | 36 × 2 | **72 MHz** | (하드웨어 규칙) |
| TIM1 클럭 | APB2_PSC = 1 이면 PCLK2 × 1 | 72 × 1 | 72 MHz | |
| ADCCLK | PCLK2 / ADCPRE | 72 / 6 | **12 MHz** (최대 14 MHz) | `RCC_ADCPCLK2_DIV6` |
| Flash 대기 | 48 < SYSCLK ≤ 72 MHz | | 2 wait states | `FLASH_LATENCY_2` |

- Nucleo-F103RB는 HSE 8 MHz를 ST-LINK의 MCO에서 받으므로 `RCC_HSE_BYPASS`를 쓴다. Proteus(C8)는 `RCC_HSE_ON`(크리스털 모드)을 쓴다. 클럭 값은 같다.

## 1. PWM 20 kHz (TIM1 CH1, PA8)

- 식: f_PWM = f_TIM / ((PSC+1)(ARR+1))
- 대입: 72 MHz / ((0+1)(3599+1)) = 72,000,000 / 3600
- 결과: **20.000 kHz**, 주기 50 µs
- 듀티 분해능: 1/(ARR+1) = 1/3600 → log2(3600) ≈ **11.8 bit**
- 듀티 식: CCR = D(%) × (ARR+1) / 100 → 50 % 이면 CCR = 1800, 25 % 이면 900
- ADC 값과의 연결: CCR = ADC_avg × (ARR+1) / 4096 (ADC 0~4095 → CCR 0~3599, 듀티 0~99.98 %)
- 설정값: `TIM1->PSC = 0`, `TIM1->ARR = 3599`, `CCMR1.OC1M = 110`(PWM1), `CCER.CC1E = 1`, `CR1.ARPE = 1`
- TIM1은 고급 타이머라 **`BDTR.MOE = 1`**이어야 핀으로 출력된다. `HAL_TIM_PWM_Start()`가 MOE를 켠다.

## 2. ADC 샘플링 1 kHz (TIM3 TRGO 트리거, PA0 = ADC1_IN0)

- 식: f_trig = f_TIM3 / ((PSC+1)(ARR+1))
- 대입: 72 MHz / ((71+1)(999+1)) = 72,000,000 / 72,000
- 결과: **1.000 kHz** (샘플 간격 1.000 ms), 채널 1개
- 설정값: `TIM3->PSC = 71`, `TIM3->ARR = 999`, `TIM3->CR2.MMS = 010`(Update → TRGO),
  `ADC1->CR2.EXTSEL = 100`(TIM3_TRGO), `EXTTRIG = 1`, `CONT = 0`, `SCAN = 0`
- 주의: APB1이 36 MHz여도 TIM3 클럭은 **72 MHz**(×2 규칙). 36 MHz로 잘못 계산하면 PSC = 35가 되어 실제 2 kHz가 된다.

### 변환 시간 (1 ms 안에 끝나는지 확인)

- 식: T_conv = (샘플링 사이클 + 12.5) / ADCCLK
- 대입: (55.5 + 12.5) / 12 MHz = 68 / 12 MHz
- 결과: **5.67 µs** (샘플 간격 1 ms의 약 0.57 %)
- 설정값: `ADC1->SMPR2.SMP0 = 101` (55.5 cycles)
- 분해능: 12 bit, 1 LSB = 3.3 V / 4096 ≈ **0.806 mV**. 전압 환산: V(mV) = ADC × 3300 / 4095

## 3. DMA (ADC1 → DMA1 Channel1)

- 버퍼 길이 N = 100, 순환(circular) 모드, 16비트(halfword) 전송
- 식: T_half = (N/2) / f_s, T_full = N / f_s
- 대입: 50 / 1 kHz, 100 / 1 kHz
- 결과: 반 전송 인터럽트(HT) **50 ms마다**, 전송 완료(TC) **100 ms마다**
  → 50 ms마다 50개 평균을 계산해 PWM 듀티를 갱신하고, 100 ms마다 UART로 출력
- 설정값: `CCR1.CIRC = 1`, `MINC = 1`, `PSIZE = MSIZE = 01`(16 bit), `HTIE = TCIE = 1`, `CNDTR = 100`, `PL = 10`(High)
- 평균의 효과: 50개 평균 → 무작위 잡음은 약 1/√50 ≈ 0.14배로 줄어든다

## 4. UART (USART2, 115200 bps, 8N1, PA2/PA3)

- 식: USARTDIV = f_PCLK1 / (16 × baud)
- 대입: 36,000,000 / (16 × 115,200)
- 결과: 19.53 → Mantissa = 19 (0x13), Fraction = round(0.53 × 16) = 8 (HAL 정수 계산 기준)
- 설정값: **`USART2->BRR = 0x138`** (19×16 + 8 = 312)
- 실제 보율: 36 MHz / (16 × 19.5) = **115,384.6 bps**, 오차 **+0.16 %** (허용 범위 ±2 % 안)
- 프레임: 8N1 = 시작 1 + 데이터 8 + 정지 1 = 10 bit → 1바이트 86.8 µs, 최대 11,520 B/s
- 출력량: 한 줄 약 66 B × 10회/s = 660 B/s → 회선 사용률 약 **5.7 %**
  한 줄 전송 시간 66 × 86.8 µs ≈ 5.7 ms < 반 버퍼 주기 50 ms → 블로킹 전송이어도 다음 블록을 놓치지 않는다

## 5. IWDG (Watchdog)

- 식: T_out = (4 × 2^PR) × (RLR + 1) / f_LSI
- 대입: 프리스케일러 32 (PR = 3), RLR = 1249, f_LSI = 40 kHz(typ)
  → 32 × 1250 / 40,000
- 결과: **1.0 s** (LSI 허용 범위 30~60 kHz → 실제 0.67~1.33 s. 실측해 비교할 것)
- 설정값: `IWDG->PR = 3`, `IWDG->RLR = 1249`, `IWDG->KR = 0xCCCC`(시작), `0xAAAA`(리프레시)
- 리프레시 조건: DMA 반/완료 콜백 수가 늘었을 때만(50 ms마다) → 여유 20배. ADC·TIM3·DMA 중 하나라도 멈추면 약 1 s 뒤 리셋

## 6. GPIO

| 핀 | 용도 | 설정 |
|---|---|---|
| PA5 | 상태 LED (Nucleo LD2) | 출력 푸시풀. FOLLOW 모드: 100 ms마다 토글(5 Hz 점멸), FIXED50 모드: 켜짐 |
| PA6 | 샘플링 시점 마커 | TIM3 업데이트 ISR에서 토글 → 주파수 **500 Hz**(주기 2 ms), 에지 간격 1 ms = 샘플 주기 |
| PC13 | 모드 버튼 (Nucleo B1) | EXTI 하강 에지, 200 ms 디바운스 |

## 7. 자원 배분표

| 자원 | 사용처 | 핀/채널 | 인터럽트 우선순위 |
|---|---|---|---|
| TIM1 | PWM 20 kHz | CH1 = PA8 | - |
| TIM3 | ADC 트리거 1 kHz + 마커 토글 | TRGO, (PA6 GPIO) | 2 |
| ADC1 | 아날로그 입력 | IN0 = PA0 | - |
| DMA1 | ADC 결과 전송 | Channel 1 | 1 (가장 높음) |
| USART2 | 상태 출력/명령 수신 | PA2 TX, PA3 RX | 2 |
| EXTI13 | 버튼 | PC13 | 3 |
| IWDG | 감시 | LSI 40 kHz | - |
| SysTick | HAL 1 ms 틱 | - | 0 (HAL 기본) |
