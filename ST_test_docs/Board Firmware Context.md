---
type: hw-context
last-verified: 2026-11-17
firmware-commit: a1b2c3d
---

## 0. Identity
- MCU: STM32F303K8Tx
- Board: Nucleo-F303K8
- Core: Cortex-M4,
- Toolchain: STM32CubeIDE
- SDK: STM32CubeIDE v2.1.1, HAL, CubeMX-generated init
- RTOS: FreeRTOS 10.0.1
	- LIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY = 5
	- CMSIS v1
- Debug: ST-LINK, SWD
- Build: asserts on, no semihosting

## 1. Clocks & Power
- HSI RC: 8 MHz crystal
- System Clock Mux:
	- SYSCLK 8 MHz, 
	- HCLK 8 MHz, 
	- APB1/2 8 MHz
- Kernel clocks:  
	- USART3 = PCLK1 8 MHz

## 2. Memory
- Allocation: Dynamic / Static
- TOTAL_HEAP_SIZE: 3072 Bytes
- Management scheme: heap_4

## 3. Pin map (relevant buses only)
| Pin  | AF   | Function  | Net       | External   | Notes |
| ---- | ---- | --------- | --------- | ---------- | ----- |
| PA2  | AFPP | USART2_TX | VCP_TX    | USB-C port | N/A   |
| PA3  | OPP  | RS485_DE  | RS485_DE  | Pmod_DE    | "     |
| PA4  | OPP  | RS485_nRE | RS485_nRE | Pmod_RE    | "     |
| PA9  | AFPP | USART1_TX | USART1_TX | Pmod_RX    | "     |
| PA10 | AFPP | USART1_RX | USART1_RX | Pmod_TX    | "     |
| PA13 | N/A  | SWDIO     | SWDIO     | USB-C      | "     |
| PA14 | N/A  | SWCLK     | SWCLK     | "          | "     |
| PA15 | AFPP | USART2_RX | VCP_RX    | "          | "     |

## 4. Peripherals in use
- USART1: 115200 8N1
- USART2: 115200 8N1

## 5. Interrupts

N/A

## 6. External devices
- Pmod-RS485

## 7. NOT present / NOT enabled
- 

## 8. Project lore / known traps
- 

## 9. Instrumentation & constraints
- Have: 100 MHz 2-ch scope, Logic 8, RTT. No bus analyzer.
- Can reflash freely. Cannot rework PCB (4 assembled units).