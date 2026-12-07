/*
 * mco.h
 * MCO1 (microcontroller clock output 1) on PA8: puts an internal clock on a
 * pin to see it with the oscilloscope. Source and prescaler by command.
 * Author: Mateo Quiceno Zapata
 */

#ifndef MCO_H
#define MCO_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
	MCO_HSI = 0, /* 16 MHz internal RC */
	MCO_LSE,     /* 32.768 kHz crystal X2 of the Nucleo */
	MCO_PLL      /* PLL output = SYSCLK = 100 MHz */
} mco_src_t;

#define MCO_PRE_MIN 1U
#define MCO_PRE_MAX 5U

void mco_Init(void); /* PA8 AF0, starts the LSE (no wait), output HSI / 1 */
bool mco_SetSource(mco_src_t src); /* false if LSE chosen and not running yet */
bool mco_SetPrescaler(uint8_t pre); /* 1..5, false otherwise */
mco_src_t mco_GetSource(void);
uint8_t mco_GetPrescaler(void);
uint32_t mco_GetFreq(void); /* Hz on PA8 = source / prescaler */
const char *mco_SourceName(mco_src_t src); /* "hsi", "lse", "pll" */
bool mco_LseReady(void); /* LSERDY flag */

#endif /* MCO_H */
