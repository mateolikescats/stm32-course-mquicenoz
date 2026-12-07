/*
 * ds1307.h
 * DS1307 real-time clock (Tiny RTC module) on I2C2 at 0x68. Keeps the time
 * with its own 32.768 kHz crystal and the CR2032 when the board is off.
 * Author: Mateo Quiceno Zapata
 */

#ifndef DS1307_H
#define DS1307_H

#include <stdbool.h>
#include <stdint.h>

#define DS1307_ADDR 0x68U /* fixed 7-bit address */

typedef struct
{
	uint8_t hours;   /* 0..23 */
	uint8_t minutes; /* 0..59 */
	uint8_t seconds; /* 0..59 */
	uint8_t date;    /* 1..31 */
	uint8_t month;   /* 1..12 */
	uint8_t year;    /* 0..99 -> 2000..2099 */
} rtc_time_t;

bool ds1307_Init(void); /* false if it does not answer; starts the oscillator if it was halted */
bool ds1307_GetTime(rtc_time_t *t); /* reads time and date in one burst */
bool ds1307_SetTime(uint8_t hours, uint8_t minutes, uint8_t seconds); /* 24-hour mode; false if out of range */
bool ds1307_SetDate(uint8_t date, uint8_t month, uint8_t year); /* year 0..99; false if out of range */

#endif /* DS1307_H */
