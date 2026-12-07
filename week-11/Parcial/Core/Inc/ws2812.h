/*
 * ws2812.h
 * WS2812B (NeoPixel) strip driven by SPI1 MOSI on PB5, through the
 * SN74HCT245 buffer (3.3 V -> 5 V). The frame is sent by DMA2 Stream3.
 * Author: Mateo Quiceno Zapata
 */

#ifndef WS2812_H
#define WS2812_H

#include <stdint.h>

#define WS2812_COUNT 3U /* LEDs on the strip */

void ws2812_Init(void);
void ws2812_SetAll(uint8_t red, uint8_t green, uint8_t blue); /* only RAM */
void ws2812_Set(uint8_t index, uint8_t red, uint8_t green, uint8_t blue); /* only RAM */
void ws2812_Show(void); /* copies the colors and starts the DMA: returns at once (waits <= 0.4 ms if a frame is still leaving) */

#endif /* WS2812_H */
