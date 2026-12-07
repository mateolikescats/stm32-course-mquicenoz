/*
 * oled.h
 * SSD1306 0.96" OLED, 128x64, on I2C2 at 0x3C. Everything is drawn into a
 * framebuffer in RAM; oled_Update() sends it to the screen.
 * Author: Mateo Quiceno Zapata
 */

#ifndef OLED_H
#define OLED_H

#include <stdbool.h>
#include <stdint.h>

#define OLED_ADDR    0x3CU /* 7-bit address (some boards print it as 0x78 = 0x3C << 1) */
#define OLED_WIDTH   128U  /* pixels */
#define OLED_HEIGHT  64U   /* pixels */
#define OLED_PAGES   (OLED_HEIGHT / 8U) /* 8 pages of 8 pixel rows */

typedef enum
{
	OLED_FONT_SMALL, /* 6x8 px: 21 characters x 8 lines */
	OLED_FONT_BIG    /* 12x16 px (small font doubled): 10 characters x 4 lines */
} oled_font_t;

bool oled_Init(void); /* false if the OLED does not answer */
void oled_Clear(void); /* framebuffer to black (screen changes at oled_Update) */
void oled_WriteString(uint8_t x, uint8_t page, const char *text, oled_font_t font); /* x in pixels, page 0..7 */
bool oled_Update(void); /* sends the whole framebuffer (~93 ms at 100 kHz) */

#endif /* OLED_H */
