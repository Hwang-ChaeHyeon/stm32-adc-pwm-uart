# ADC → PWM 제어 시스템 (STM32F103RB)

**한 줄 요약:** 아날로그 입력을 1 kHz로 샘플링(TIM3 트리거 + DMA)해 50 ms마다 평균을 내고, 그 값으로 20 kHz PWM 듀티를 바꾸며, 상태를 UART로 출력하고 IWDG로 데이터 흐름을 감시하는 시스템.

## 스펙

| 구분 | 주변장치 | 핵심 설정 |
|---|---|---|
| 필수 | ADC1 | PA0(IN0), 채널 1개, **1 kHz** 샘플링 (TIM3 TRGO 트리거, PSC=71, ARR=999), 55.5 cycles, ADCCLK 12 MHz |
| 필수 | PWM (TIM1 CH1) | PA8, **20 kHz** (PSC=0, ARR=3599), 듀티 분해능 1/3600 ≈ 11.8 bit |
| 필수 | UART (USART2) | **115200 bps, 8N1**, PA2/PA3, BRR=0x138 (오차 +0.16 %) |
| 후보 | DMA | ADC1 → DMA1 Ch1, 순환, 버퍼 100 (HT 50 ms / TC 100 ms) |
| 후보 | GPIO | PC13 버튼(EXTI, 모드 전환), PA5 LED(상태), PA6 샘플링 마커(1 ms마다 토글) |
| 후보 | IWDG | 프리스케일러 32, RLR=1249 → 1.0 s, DMA 데이터가 들어올 때만 리프레시 |

클럭: HSE 8 MHz → PLL×9 → SYSCLK 72 MHz, APB1 36 MHz(TIM3 클럭 72 MHz), APB2 72 MHz. 자세한 계산은 [docs/calculations.md](docs/calculations.md)에 있다.

## 동작 요약

```
아날로그 입력(PA0) ──> ADC1 ──(1 kHz, TIM3 TRGO)──> DMA1 Ch1 ──> 순환 버퍼[100]
                                                         │ 50 ms마다(HT/TC)
                                                         ▼
                                              50개 평균 ─> TIM1 CCR1 ─> PWM 20 kHz (PA8)
                                                         │
                                       100 ms마다 ──> USART2 ──> PC 터미널
         IWDG <── 새 DMA 블록이 왔을 때만 리프레시 (멈추면 약 1 s 뒤 리셋)
         PC13 버튼 / UART 'm' ──> 모드 전환 (FOLLOW ↔ FIXED50)
```

- **FOLLOW 모드(기본):** 입력 전압이 올라가면 PWM 듀티가 비례해서 올라간다 (0 V → 0 %, 3.3 V → 약 100 %). LED는 5 Hz로 점멸한다.
- **FIXED50 모드:** 입력과 상관없이 듀티 50 %(CCR=1800)를 유지한다. LED는 켜져 있다.
- **UART 출력 예:** `t=12300 ms adc=2048 (1650 mV) ccr=1800 duty=50.0% mode=FOLLOW`
- **UART 명령:** `m` 모드 전환, `s` 상태 출력, `h` 일부러 멈춤 → 약 1 s 뒤 IWDG 리셋, 재부팅 시 `[RESET] cause = IWDG` 출력
- **PA6:** 샘플링(TIM3 업데이트)마다 토글 → 오실로스코프로 500 Hz 구형파(에지 간격 1 ms)가 보인다

## 시연 동영상

- YouTube: (링크 입력)
- 공개 방식: (전체 공개 / 비공개+공유 중 선택해 적기)

## 폴더 구성

| 폴더 | 내용 |
|---|---|
| `firmware/` | PlatformIO 프로젝트 (`nucleo_f103rb` 실보드, `proteus_c8` 시뮬레이션) |
| `proteus/` | Proteus 프로젝트 (.pdsprj) |
| `schematic/` | 회로도 |
| `docs/` | 계산 시트, 측정 캡처 |

## 빌드 방법

VS Code + PlatformIO에서 `firmware` 폴더를 연다.
- 실보드: 환경 `nucleo_f103rb` → Upload
- Proteus용: 환경 `proteus_c8` → Build → `.pio/build/proteus_c8/firmware.hex`

## 시뮬레이션(C8)과 실보드(RB) 차이

| 항목 | 실보드 Nucleo-F103RB | Proteus STM32F103C8 |
|---|---|---|
| 패키지 | LQFP64 | LQFP48 |
| 사용 핀 | PA0, PA2, PA3, PA5, PA6, PA8, PC13 | 같음 (모두 C8에 있음, 핀 이동 없음) |
| HSE | ST-LINK MCO 8 MHz, `RCC_HSE_BYPASS` | 크리스털 8 MHz, `RCC_HSE_ON` |
| UART2 | ST-LINK 가상 COM 포트 → PC 터미널 | PA2/PA3 ↔ Virtual Terminal |
| LED/버튼 | 보드의 LD2(PA5), B1(PC13) | 외부 LED+저항, 버튼+풀업 저항 |
| ADC 입력 | AD2 파형 발생기 (오프셋 1.65 V, 진폭 ≤ 1.65 V) | 가변저항 또는 신호 발생기 |
| 빌드 환경 | `env:nucleo_f103rb` (`-DBOARD_NUCLEO`) | `env:proteus_c8` (`-DBOARD_PROTEUS_C8`) |
