/**
 ******************************************************************************
 * @file           : strip.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : LED strip state (mode, color, brightness, count).
 ******************************************************************************
 *** DESCRIPTION

 Two layers, like the OLED :

   commands.c --strip_SetXxx()--> strip.c (what to show) --ws2812_Set/Show--> ws2812.c (how to send it)

 Every setter calls strip_Apply(), so a command changes the strip at once.

 ***BRIGHTNESS

   Each channel is scaled:  out = color x bright / 255
   color 255,0,0 with bright 64 -> 64,0,0
   Keep it low on USB power: one LED at full white draws ~60 mA.

 ***MODE AXIS (standby, the mode at reset)

   main.c detects movement on each axis and calls strip_SetAxes():

     LED 1 red   = X moving      LED 2 green = Y moving      LED 3 blue = Z moving

   Brightness comes from "led bright". The strip is only sent again when
   something changes, not on every sample.

 ***MODE VIB (step 8)

   main.c calls strip_SetVib() after each analysed buffer (every 0.64 s):

   frequency  10 Hz ........ 55 Hz ........ 100 Hz
   hue        0 (red) ..... 120 (green) .... 240 (blue)
   LEDs lit   1 (10..39 Hz)   2 (40..69 Hz)   3 (70..100 Hz)

   amplitude  0 .......................... 1000 mg (1 g) or more
   bright     4 .......................... 255

   In this mode "led bright" is not used: the amplitude IS the brightness.
   No vibration found -> strip dark.

 ***HUE -> RGB (HSV with S = V = 100 %)

   hue 0..359 in six 60-degree sectors; 'rise' grows 0..255 inside a sector:
     0..59    R=255      G=rise     B=0
    60..119   R=255-rise G=255      B=0
   120..179   R=0        G=255      B=rise
   180..239   R=0        G=255-rise B=255
   (240..359 is not used: 100 Hz stops at blue)
 */

#include "strip.h"
#include "ws2812.h"
#include "vib.h"

//Constants (vib mode)
#define STRIP_HUE_MAX      240U //100 Hz = blue
#define STRIP_VIB_FULL_MG  1000U //1 g = full brightness
#define STRIP_VIB_MIN_BRT  4U //a weak vibration is still visible

//State (defaults at reset)
static strip_mode_t strip_mode = STRIP_AXIS; //standby: shows the board's movement
static bool strip_axes[3] = {false, false, false}; //axis mode: X, Y, Z moving
static const uint8_t strip_axis_rgb[3][3] = {{255U, 0U, 0U}, {0U, 255U, 0U}, {0U, 0U, 255U}}; //X red, Y green, Z blue
static uint8_t strip_red = 255U, strip_green = 255U, strip_blue = 255U; //white
static uint8_t strip_bright = 32U; //1/8 of full: comfortable on USB power
static uint8_t strip_count = WS2812_COUNT; //all LEDs
static uint8_t strip_vib_rgb[3] = {0U, 0U, 0U}; //vib mode: color from the frequency
static uint8_t strip_vib_bright = 0U; //vib mode: brightness from the amplitude
static uint8_t strip_vib_count = 0U; //vib mode: LEDs lit (0 = no vibration)

//Functions
static void strip_Apply(void); //state -> ws2812 buffer -> strip
static uint8_t strip_Scale(uint8_t value, uint8_t bright); //value x bright / 255
static void strip_Hue(uint16_t hue, uint8_t rgb[3]); //hue 0..239 -> full color

//Hardware
void strip_Init(void)
{
	ws2812_Init(); //SPI1 on PB5, strip dark
	strip_Apply(); //mode axis, nothing moving yet: dark
}

void strip_SetAxes(bool x, bool y, bool z)
{
	if ((x == strip_axes[0]) && (y == strip_axes[1]) && (z == strip_axes[2]))
	{
		return; //nothing changed: do not send the strip again
	}
	strip_axes[0] = x;
	strip_axes[1] = y;
	strip_axes[2] = z;
	if (strip_mode == STRIP_AXIS)
	{
		strip_Apply();
	}
}

void strip_SetVib(bool valid, uint16_t freq_x10, uint16_t amp_mg)
{
	uint32_t f; //frequency clamped to 10.0..100.0 Hz, x10
	uint32_t b; //brightness from the amplitude

	if (!valid)
	{
		strip_vib_count = 0U; //no vibration: dark
	}
	else
	{
		f = freq_x10;
		f = (f < VIB_FREQ_MIN_X10) ? VIB_FREQ_MIN_X10 : f;
		f = (f > VIB_FREQ_MAX_X10) ? VIB_FREQ_MAX_X10 : f;
		f -= VIB_FREQ_MIN_X10; //0..900

		strip_Hue((uint16_t)((f * STRIP_HUE_MAX) / (VIB_FREQ_MAX_X10 - VIB_FREQ_MIN_X10)), strip_vib_rgb);
		strip_vib_count = (uint8_t)(1U + ((f * WS2812_COUNT) / (VIB_FREQ_MAX_X10 - VIB_FREQ_MIN_X10 + 1U))); //1..N

		b = ((uint32_t)amp_mg * 255U) / STRIP_VIB_FULL_MG;
		b = (b > 255U) ? 255U : b;
		b = (b < STRIP_VIB_MIN_BRT) ? STRIP_VIB_MIN_BRT : b;
		strip_vib_bright = (uint8_t)b;
	}
	if (strip_mode == STRIP_VIB)
	{
		strip_Apply();
	}
}

//Settings
void strip_SetMode(strip_mode_t mode)
{
	strip_mode = mode;
	strip_Apply();
}

strip_mode_t strip_GetMode(void)
{
	return strip_mode;
}

void strip_SetColor(uint8_t red, uint8_t green, uint8_t blue)
{
	strip_red = red;
	strip_green = green;
	strip_blue = blue;
	strip_Apply();
}

void strip_GetColor(uint8_t *red, uint8_t *green, uint8_t *blue)
{
	*red = strip_red;
	*green = strip_green;
	*blue = strip_blue;
}

void strip_SetBright(uint8_t bright)
{
	strip_bright = bright;
	strip_Apply();
}

uint8_t strip_GetBright(void)
{
	return strip_bright;
}

bool strip_SetCount(uint8_t count)
{
	if (count > WS2812_COUNT)
	{
		return false; //the strip is not that long
	}
	strip_count = count;
	strip_Apply();
	return true;
}

uint8_t strip_GetCount(void)
{
	return strip_count;
}

const char *strip_ModeName(strip_mode_t mode)
{
	if (mode == STRIP_ON)
	{
		return "on";
	}
	if (mode == STRIP_AXIS)
	{
		return "axis";
	}
	if (mode == STRIP_VIB)
	{
		return "vib";
	}
	return "off";
}

//Actions
static void strip_Apply(void)
{
	for (uint8_t i = 0U; i < WS2812_COUNT; i++)
	{
		if ((strip_mode == STRIP_ON) && (i < strip_count)) //lit LED
		{
			ws2812_Set(i, strip_Scale(strip_red, strip_bright), strip_Scale(strip_green, strip_bright),
			           strip_Scale(strip_blue, strip_bright));
		}
		else if ((strip_mode == STRIP_AXIS) && (i < 3U) && strip_axes[i]) //LED i = axis i, moving
		{
			ws2812_Set(i, strip_Scale(strip_axis_rgb[i][0], strip_bright), strip_Scale(strip_axis_rgb[i][1], strip_bright),
			           strip_Scale(strip_axis_rgb[i][2], strip_bright));
		}
		else if ((strip_mode == STRIP_VIB) && (i < strip_vib_count)) //frequency -> color and count
		{
			ws2812_Set(i, strip_Scale(strip_vib_rgb[0], strip_vib_bright), strip_Scale(strip_vib_rgb[1], strip_vib_bright),
			           strip_Scale(strip_vib_rgb[2], strip_vib_bright));
		}
		else //off, or beyond the count
		{
			ws2812_Set(i, 0U, 0U, 0U);
		}
	}
	ws2812_Show(); //send the whole strip
}

static uint8_t strip_Scale(uint8_t value, uint8_t bright)
{
	return (uint8_t)(((uint16_t)value * bright) / 255U); //255 x 255 = 65025 fits in 16 bits
}

static void strip_Hue(uint16_t hue, uint8_t rgb[3])
{
	hue = (hue > 239U) ? 239U : hue; //240 would start the next sector (cyan): stop just before
	uint8_t sector = (uint8_t)(hue / 60U); //0..3
	uint8_t rise = (uint8_t)(((hue % 60U) * 255U) / 60U); //0..250 inside the sector

	switch (sector)
	{
	case 0U:  rgb[0] = 255U;                   rgb[1] = rise;                   rgb[2] = 0U;   break; //red -> yellow
	case 1U:  rgb[0] = (uint8_t)(255U - rise); rgb[1] = 255U;                   rgb[2] = 0U;   break; //yellow -> green
	case 2U:  rgb[0] = 0U;                     rgb[1] = 255U;                   rgb[2] = rise; break; //green -> cyan
	default:  rgb[0] = 0U;                     rgb[1] = (uint8_t)(255U - rise); rgb[2] = 255U; break; //cyan -> blue
	}
}
