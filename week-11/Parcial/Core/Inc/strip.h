/*
 * strip.h
 * What the LED strip shows: mode, color, brightness and how many LEDs are
 * lit. Uses the ws2812 driver to send it. The "led" commands change it.
 * Author: Mateo Quiceno Zapata
 */

#ifndef STRIP_H
#define STRIP_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
	STRIP_OFF, /* all LEDs off */
	STRIP_ON,  /* fixed color, brightness and count, set by command */
	STRIP_AXIS, /* standby: LED 1/2/3 flash when the board moves in X/Y/Z */
	STRIP_VIB  /* follows the vibration: frequency -> hue + count, amplitude -> brightness */
} strip_mode_t;

void strip_Init(void); /* ws2812 + mode axis (standby) */
void strip_SetAxes(bool x, bool y, bool z); /* axis mode: which axes are moving now */
void strip_SetVib(bool valid, uint16_t freq_x10, uint16_t amp_mg); /* vib mode: hue + count from f, brightness from amplitude */
void strip_SetMode(strip_mode_t mode);
strip_mode_t strip_GetMode(void);
void strip_SetColor(uint8_t red, uint8_t green, uint8_t blue);
void strip_GetColor(uint8_t *red, uint8_t *green, uint8_t *blue);
void strip_SetBright(uint8_t bright); /* 0..255 */
uint8_t strip_GetBright(void);
bool strip_SetCount(uint8_t count); /* 0..WS2812_COUNT; false if more */
uint8_t strip_GetCount(void);
const char *strip_ModeName(strip_mode_t mode); /* "off", "on", "axis", "vib" */

#endif /* STRIP_H */
