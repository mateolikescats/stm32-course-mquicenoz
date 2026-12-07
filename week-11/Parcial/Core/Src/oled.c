/**
 ******************************************************************************
 * @file           : oled.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : SSD1306 128x64 OLED driver over I2C2 (framebuffer).
 ******************************************************************************
 *** DESCRIPTION

 The CPU draws into framebuffer[] in RAM, then oled_Update() copies the 1024
 bytes to the SSD1306's own memory (GDDRAM) in one I2C transfer:

   font5x7 (flash) --draw--> framebuffer[1024] (RAM) --I2C2--> SSD1306 GDDRAM

 ***MEMORY LAYOUT (same in the framebuffer and in the SSD1306)

   8 pages x 128 columns. One byte = 8 vertical pixels, bit 0 on top.

             col 0    col 1         col 127
   page 0  [byte 0 ][byte 1 ] ... [byte 127]   rows  0..7
   page 1  [byte128][byte129] ... [byte 255]   rows  8..15
   ...
   page 7  [byte896]          ... [byte1023]   rows 56..63

   index = page * 128 + column

 ***CONTROL BYTE (first byte after the address)

   0x00 -> the bytes that follow are commands
   0x40 -> the bytes that follow are pixel data
 */

#include <string.h>
#include "stm32f4xx_hal.h"
#include "oled.h"
#include "i2c2.h"
#include "font5x7.h"

//Constants
#define OLED_CTRL_CMD    0x00U //control byte: commands follow
#define OLED_CTRL_DATA   0x40U //control byte: pixel data follows
#define OLED_POWERUP_MS  100U //the panel needs time after VCC before accepting commands
#define OLED_CHAR_WIDTH  (FONT_WIDTH + 1U) //5 font columns + 1 blank column

//Framebuffer (static: only this file draws into it)
static uint8_t framebuffer[OLED_WIDTH * OLED_PAGES]; //1024 bytes

//Init sequence for a 128x64 module with the internal charge pump
static const uint8_t oled_init_cmds[] =
{
	0xAE,       //display OFF while configuring
	0xD5, 0x80, //clock divide ratio / oscillator frequency: default
	0xA8, 0x3F, //multiplex ratio = 64 rows - 1
	0xD3, 0x00, //display offset = 0
	0x40,       //start line = 0
	0x8D, 0x14, //CHARGE PUMP ON: without this the panel stays black
	0x20, 0x00, //memory mode = horizontal: after column 127 it jumps to the next page
	0xA1,       //segment remap: column 127 on the left (module mounted rotated)
	0xC8,       //COM scan from bottom to top (together with A1: image upright)
	0xDA, 0x12, //COM pins: alternative configuration, needed for 64 rows
	0x81, 0xCF, //contrast
	0xD9, 0xF1, //pre-charge period (for the internal charge pump)
	0xDB, 0x40, //VCOMH deselect level
	0x2E,       //scrolling off
	0xA4,       //show the RAM content (A5 would light every pixel: test mode)
	0xA6,       //normal colors (A7 = inverted)
	0xAF        //display ON
};

//Window that oled_Update writes: the whole screen
static const uint8_t oled_window_cmds[] =
{
	0x21, 0x00, 0x7F, //column address: 0 to 127
	0x22, 0x00, 0x07  //page address: 0 to 7
};

//Functions
static void oled_DrawChar(uint8_t x, uint8_t page, char c, oled_font_t font); //one character into the framebuffer
static uint16_t oled_DoubleBits(uint8_t column); //8 vertical pixels -> 16 (each pixel twice)

//Hardware
bool oled_Init(void)
{
	HAL_Delay(OLED_POWERUP_MS); //let the panel power up

	if (!i2c2_IsReady(OLED_ADDR))
	{
		return false; //no ACK: wiring, power or address (0x3D?)
	}
	if (!i2c2_Write(OLED_ADDR, OLED_CTRL_CMD, oled_init_cmds, (uint16_t)sizeof oled_init_cmds))
	{
		return false; //the init sequence did not go through
	}

	oled_Clear(); //start from a black screen
	return oled_Update(); //and send it
}

bool oled_Update(void)
{
	if (!i2c2_Write(OLED_ADDR, OLED_CTRL_CMD, oled_window_cmds, (uint16_t)sizeof oled_window_cmds))
	{
		return false; //window commands failed
	}
	return i2c2_Write(OLED_ADDR, OLED_CTRL_DATA, framebuffer, (uint16_t)sizeof framebuffer); //1024 bytes, blocking ~93 ms
}

//Actions: drawing (only RAM, nothing is sent until oled_Update)
void oled_Clear(void)
{
	(void)memset(framebuffer, 0x00, sizeof framebuffer); //all pixels off
}

void oled_WriteString(uint8_t x, uint8_t page, const char *text, oled_font_t font)
{
	uint8_t step = (font == OLED_FONT_BIG) ? (2U * OLED_CHAR_WIDTH) : OLED_CHAR_WIDTH; //pixels per character

	for (uint8_t i = 0U; (text[i] != '\0') && (i < OLED_WIDTH); i++) //bounded: never more than 128 characters
	{
		if ((uint16_t)x + step > OLED_WIDTH)
		{
			break; //the next character does not fit: cut the text
		}
		oled_DrawChar(x, page, text[i], font); //draw one character
		x = (uint8_t)(x + step); //next position
	}
}

static void oled_DrawChar(uint8_t x, uint8_t page, char c, oled_font_t font)
{
	uint8_t code = (uint8_t)c; //character as a number

	if ((code < FONT_FIRST) || (code > FONT_LAST))
	{
		code = (uint8_t)'?'; //no glyph for it: show '?'
	}
	const uint8_t *glyph = font5x7[code - FONT_FIRST]; //its 5 column bytes

	if (font == OLED_FONT_SMALL)
	{
		if (page >= OLED_PAGES)
		{
			return; //outside the screen
		}
		for (uint8_t col = 0U; col < OLED_CHAR_WIDTH; col++)
		{
			uint8_t bits = (col < FONT_WIDTH) ? glyph[col] : 0x00U; //6th column = blank space
			framebuffer[(page * OLED_WIDTH) + x + col] = bits; //one byte = 8 vertical pixels
		}
	}
	else //OLED_FONT_BIG: every pixel becomes 2x2, the character uses 2 pages
	{
		if ((page + 1U) >= OLED_PAGES)
		{
			return; //needs this page and the next one
		}
		for (uint8_t col = 0U; col < OLED_CHAR_WIDTH; col++)
		{
			uint8_t bits = (col < FONT_WIDTH) ? glyph[col] : 0x00U; //6th column = blank space
			uint16_t tall = oled_DoubleBits(bits); //16 vertical pixels
			uint16_t index = (uint16_t)((page * OLED_WIDTH) + x + (2U * col)); //top page, left column

			framebuffer[index]                   = (uint8_t)(tall & 0xFFU); //top half, left
			framebuffer[index + 1U]              = (uint8_t)(tall & 0xFFU); //top half, right (column doubled)
			framebuffer[index + OLED_WIDTH]      = (uint8_t)(tall >> 8);    //bottom half (next page), left
			framebuffer[index + OLED_WIDTH + 1U] = (uint8_t)(tall >> 8);    //bottom half, right
		}
	}
}

//Pixel n of the column becomes pixels 2n and 2n+1:  0b101 -> 0b110011
static uint16_t oled_DoubleBits(uint8_t column)
{
	uint16_t result = 0U; //16 vertical pixels

	for (uint8_t bit = 0U; bit < 8U; bit++)
	{
		if ((column & (1U << bit)) != 0U)
		{
			result |= (uint16_t)(0x3U << (2U * bit)); //two pixels for one
		}
	}
	return result;
}
