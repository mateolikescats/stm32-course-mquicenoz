/*
 * font5x7.h
 * 5x7 ASCII font for the OLED. One character = 5 column bytes, bit 0 = top row.
 * Author: Mateo Quiceno Zapata
 */

#ifndef FONT5X7_H
#define FONT5X7_H

#include <stdint.h>

#define FONT_WIDTH  5U    /* columns per character (one more blank column is added when drawing) */
#define FONT_FIRST  0x20U /* ' ' */
#define FONT_LAST   0x7EU /* '~' */

extern const uint8_t font5x7[FONT_LAST - FONT_FIRST + 1U][FONT_WIDTH];

#endif /* FONT5X7_H */
