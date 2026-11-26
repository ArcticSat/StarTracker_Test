/*
 * rs485_loopback.h
 *
 * Stand-alone RS-422/485 loopback self-test for USART1 + PmodRS485.
 * Build with RS485_LOOPBACK_TEST=1 (`make build LOOPBACK=1`) to run this
 * instead of the ST-16 test tasks.
 *
 * Wiring (full-duplex RS-422): driver outputs looped to receiver inputs on
 * the Pmod screw terminal, Y -> A and Z -> B. No ST-16 connected.
 */
#ifndef RS485_LOOPBACK_H
#define RS485_LOOPBACK_H

#ifndef RS485_LOOPBACK_TEST
#define RS485_LOOPBACK_TEST 0
#endif

#define RS485_LOOPBACK_STACK_WORDS 384U /* 1.5 KB: printf needs headroom */

void vTaskRs485Loopback(void *pvParameters);

#endif /* RS485_LOOPBACK_H */
