/*
 * uart2.h
 * Command line on USART2 (PA2/PA3, ST-LINK virtual COM port, 115200 8N1).
 * Reception: DMA + IDLE into two ping-pong blocks. Transmission: DMA.
 * Same design as Tarea 3, Stage 4.
 * Author: Mateo Quiceno Zapata
 */

#ifndef UART2_H
#define UART2_H

void uart2_Init(void); /* USART2 + both DMA streams + banner + first prompt */
void uart2_Process(void); /* call in the main loop: assembles lines, runs commands, sends text */
#include <stdint.h>

void uart2_SendText(const char *text); /* queues text, returns at once (sent by DMA) */
uint16_t uart2_TxFree(void); /* bytes that fit in the queue now without waiting ("acc dump") */

#endif /* UART2_H */
