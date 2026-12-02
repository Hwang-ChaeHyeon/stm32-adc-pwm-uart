# Proteus 시뮬레이션 (STM32F103C8)

이 폴더에 Proteus 프로젝트(`adc_pwm_uart.pdsprj`)를 저장한다. `firmware_c8.hex`는 `env:proteus_c8`로 빌드한 펌웨어다.

## 회로 구성

| 부품 (Proteus 이름) | 연결 | 속성 |
|---|---|---|
| STM32F103C8 | - | Program File = `firmware_c8.hex` (상대경로), 크리스털 주파수 = 8 MHz |
| POT-HG (10 kΩ) | 한쪽 끝 3.3 V, 다른 끝 GND, 가운데 → **PA0** | - |
| OSCILLOSCOPE | A → **PA8** (PWM), B → **PA6** (샘플링 마커) | - |
| VIRTUAL TERMINAL | RXD ← **PA2**(TX), TXD → **PA3**(RX) | Baud 115200, 8 data, No parity, 1 stop |
| LED-GREEN + RES 330 Ω | **PA5** → 저항 → LED → GND | - |
| BUTTON + RES 10 kΩ | **PC13** ↔ 버튼 ↔ GND, PC13 ↔ 10 kΩ ↔ 3.3 V (풀업) | - |
| (선택) COUNTER TIMER | **PA8** | 주파수 모드 → 20 kHz 확인 |

## 시뮬레이션에서 확인할 것

1. 오실로스코프 A: PWM 주기 50 µs (20 kHz). 가변저항을 돌리면 듀티가 바뀐다.
2. 오실로스코프 B: PA6이 1 ms마다 반전되는 구형파 (주기 2 ms).
3. Virtual Terminal: 100 ms마다 `t=... adc=... duty=...%` 줄이 나온다. 터미널에 `m`을 치면 모드가 바뀐다.
4. 버튼을 누르면 FIXED50 모드로 바뀌어 듀티가 50 %가 된다.

## 시뮬레이션이 안 될 수 있는 항목 (직접 확인 후 보고서에 쓰기)

- **IWDG:** Proteus STM32 모델이 IWDG/LSI를 지원하지 않으면 `h` 명령을 보내도 리셋되지 않는다. 그렇다면 "Proteus 모델 미지원"을 사유로 쓰고 실보드로 보인다.
- **시뮬레이션 속도:** 72 MHz 모델은 실시간보다 느리게 돌 수 있다. 화면 아래 상태바의 시뮬레이션 시간을 기준으로 측정한다.
- 위 두 항목은 실제로 돌려 보기 전에는 단정할 수 없다. 돌려 본 결과를 그대로 기록한다.
