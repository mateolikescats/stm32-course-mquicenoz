/**
 ******************************************************************************
 * @file           : main.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : Partial exam: vibration monitor on a NUCLEO-F411RE.
 ******************************************************************************
 *** DESCRIPTION

 Measures the vibration of the board and shows it on an OLED and an LED
 strip, controlled from a serial command line. SYSCLK = 100 MHz (HSI + PLL).

 - Blinky: TIM9 toggles the status LED on PH1 every 250 ms (CPU alive).
 - ADXL345: each new sample raises INT1 -> EXTI0 -> I2C1 read by interrupts
   -> ping-pong buffers, one int16_t[512] array per axis (800 Hz). Each full buffer gives the
   frequency and amplitude of the vibration (vib.c).
 - OLED: date and time (DS1307 RTC), frequency, amplitude, strip mode.
 - WS2812B strip (SPI1 + DMA2): standby "axis" mode flashes LED 1/2/3 when
   the board moves in X/Y/Z; "vib" mode maps frequency -> color and LEDs
   lit, amplitude -> brightness.
 - MCO1 on PA8: HSI, LSE or PLL, prescaler 1..5, chosen by command.
 - USART2 + DMA (115200 8N1): "help" lists the commands (rtc, acc, led,
   mco, i2c, blink, info).

 The main loop only coordinates: commands, full sample buffers, standby
 movement and a screen refresh every 500 ms. Sampling and transfers run
 by interrupts and DMA.

 ***HARDWARE USED

 - NUCLEO-F411RE on the breadboard adapter (Breadboard_NucleoSTM_v3_rev2).
   The adapter does NOT bring out PA2, PA3, PA13, PA14, PA15, PB3, PB4,
   PC14, PC15.
 - Status LED + resistor on PH1: the blinky.
 - OLED 0.96" SSD1306 (I2C2 0x3C): VCC -> 3V3, SCL -> PB10, SDA -> PB9.
   Its pull-ups (to 3.3 V) are the only pull-ups of I2C2.
 - Tiny RTC DS1307 (I2C2 0x68): VCC -> 5V, SCL -> PB10, SDA -> PB9, CR2032.
 - ADXL345 GY-291 (I2C1 0x53): VCC -> 3V3, SCL -> PB6, SDA -> PB7,
   CS -> 3V3, SDO -> GND, INT1 -> PA0.
 - WS2812B strip, 3 LEDs: PB5 -> SN74HCT245 A1 -> B1 -> 330 ohm -> DIN.
   Buffer: VCC 5V, DIR -> 5V, OE -> GND, unused A inputs -> GND.

 ***WHAT THE SCREEN SHOWS

   +---------------------+
   |06/12/2026           |  page 0    date (DS1307)
   |  14:32:10           |  pages 1-2 time, big font (DS1307)
   |                     |
   |Freq:  23.4 Hz  Z    |  page 4    vib.c, axis that moves the most
   |Amp:   0.35 g        |  page 5    vib.c, half peak-to-peak
   |LED: axis            |  page 6    "led mode" (axis = standby)
   |RTC ok  ACC ok       |  page 7    which devices answered at start-up
   +---------------------+

 ***PINS MAP

 +---------------------+-------------+-------+------------------------------+
 | Function            | Pin         | AF    | Peripheral                   |
 +---------------------+-------------+-------+------------------------------+
 | Blinky              | PH1         | GPIO  | TIM9 update interrupt        |
 | USART2 TX / RX      | PA2 / PA3   | AF7   | ST-LINK virtual COM port     |
 | OLED + DS1307       | PB10 / PB9  | AF4/9 | I2C2 SCL / SDA, 100 kHz      |
 | ADXL345             | PB6 / PB7   | AF4   | I2C1 SCL / SDA, 400 kHz      |
 | ADXL345 INT1        | PA0         | -     | EXTI0                        |
 | MCO1                | PA8         | AF0   | RCC                          |
 | WS2812B data        | PB5         | AF5   | SPI1_MOSI                    |
 +---------------------+-------------+-------+------------------------------+
 */

#include <stdio.h>
#include "stm32f4xx_hal.h"
#include "system.h"
#include "blinky.h"
#include "i2c2.h"
#include "oled.h"
#include "ds1307.h"
#include "i2c1.h"
#include "adxl345.h"
#include "strip.h"
#include "uart2.h"
#include "mco.h"
#include "accel.h"
#include "vib.h"
#include "commands.h"

//Constants
#define SCREEN_PERIOD_MS 500U //twice per second: the seconds never look stuck
#define TEXT_LEN         22U //21 small characters + '\0'
#define MOTION_PERIOD_MS 20U //look at the newest sample 50 times per second
#define MOTION_THRESHOLD 40 //counts away from the resting value = moving (40 x 3.9 mg = 0.16 g)
#define MOTION_HOLD_MS   200U //LED stays on this long after the last movement: a visible flash
#define MOTION_SMOOTH    8 //resting value follows the signal by 1/8 of the difference per sample

//State
static bool rtc_ok = false; //DS1307 answered at start-up
static bool adxl_ok = false; //ADXL345 answered with ID 0xE5

//Debug: watch in the debugger if the screen stays black
static volatile uint32_t oled_error = 0U; //I2C2 error code (0x04 = no ACK)

//Functions
static void screen_Draw(void); //fills the framebuffer and sends it
static void motion_Check(uint32_t now); //standby: which axis is moving -> strip LEDs
static void samples_Process(void); //full ping-pong buffer -> analysis, strip, dump

int main(void)
{
	uint32_t last_ms = 0U; //last screen refresh

	HAL_Init(); //SysTick at 1 ms, NVIC priority grouping, flash prefetch
	SystemClock_Config(); //HSI + PLL = 100 MHz, APB1 50 MHz, APB2 100 MHz
	blinky_Init(250U); //toggle every 250 ms

	i2c2_Init(); //I2C2 at 100 kHz on PB10/PB9: OLED + DS1307
	if (!oled_Init())
	{
		oled_error = i2c2_GetError(); //why it failed, for the debugger
		Error_Handler(); //no screen: blinky freezes
	}
	rtc_ok = ds1307_Init(); //starts the RTC oscillator if it was halted

	i2c1_Init(); //I2C1 at 400 kHz on PB6/PB7: ADXL345 alone
	adxl_ok = adxl_Init(); //ID 0xE5 + measure mode
	if (adxl_ok)
	{
		adxl_ok = accel_Init(); //800 Hz, DATA_READY -> INT1 -> EXTI0, sampling starts
	}

	strip_Init(); //SPI1 on PB5, standby mode "axis"
	mco_Init(); //PA8 = HSI / 1, LSE starting in the background

	uart2_Init(); //USART2 + DMA command line, banner and prompt

	while (1)
	{
		uart2_Process(); //commands: assemble lines, run them, send answers

		uint32_t now = HAL_GetTick(); //ms since reset

		accel_Poll(); //real sample rate, stuck guard
		samples_Process(); //a full buffer: frequency, amplitude, strip vib, dump
		motion_Check(now); //standby: X/Y/Z movement -> LED 1/2/3

		if (((now - last_ms) >= SCREEN_PERIOD_MS) && !commands_DumpBusy()) //no 93 ms pauses while dumping
		{
			last_ms = now; //next refresh
			screen_Draw();
		}
	}
}

/* Standby movement detector. For each axis it keeps a slow "resting value"
   (a moving average). Gravity and a steady tilt end up inside it, so only a
   CHANGE counts as movement:

     raw  ----\/\/\----------\/\/\-----     sample
     rest ----------------------------      follows raw slowly (1/8 per sample)
     |raw - rest| > 40 counts -> moving -> that LED on for 200 ms

   Fixed point: rest is kept x8 (rest8), so the 1/8 step does not lose the
   small differences to integer division. */
static void motion_Check(uint32_t now)
{
	static uint32_t last_ms = 0U; //last sample
	static int32_t rest8[3] = {0, 0, 0}; //resting value x 8, per axis
	static uint32_t moved_ms[3] = {0U, 0U, 0U}; //time of the last movement, per axis
	static bool started = false; //rest8 holds a real value
	acc_sample_t s; //newest sample from the sampler
	int16_t raw[3]; //X, Y, Z
	bool on[3]; //LED state per axis

	if (!adxl_ok || ((now - last_ms) < MOTION_PERIOD_MS))
	{
		return; //no sensor, or not time yet
	}
	last_ms = now;
	accel_GetLatest(&s); //no I2C here: the interrupts already read it
	raw[0] = s.x;
	raw[1] = s.y;
	raw[2] = s.z;

	for (uint8_t i = 0U; i < 3U; i++)
	{
		if (!started)
		{
			rest8[i] = (int32_t)raw[i] * MOTION_SMOOTH; //first sample: start at rest
		}
		int32_t diff = (int32_t)raw[i] - (rest8[i] / MOTION_SMOOTH); //distance from rest
		rest8[i] += diff; //rest += diff / 8, written in the x8 scale
		if ((diff > MOTION_THRESHOLD) || (diff < -MOTION_THRESHOLD))
		{
			moved_ms[i] = now; //this axis is moving
		}
		on[i] = started && ((now - moved_ms[i]) < MOTION_HOLD_MS); //keep it on for a short flash
	}
	started = true;

	strip_SetAxes(on[0], on[1], on[2]); //only sends the strip when something changes
}

/* One full buffer (every 0.64 s at 800 Hz). The analysis runs once per
   buffer; the buffer is given back when the dump (if any) has finished. */
static void samples_Process(void)
{
	static bool analysed = false; //the buffer in hand was already analysed
	acc_block_t block; //the three axis arrays of the full buffer
	vib_result_t v; //result

	if (!accel_GetFull(&block))
	{
		return; //still filling
	}
	if (!analysed)
	{
		vib_Analyze(&block, (uint16_t)ACC_BUF_LEN, adxl_GetRate()); //frequency + amplitude
		vib_Get(&v);
		strip_SetVib(v.valid, v.freq_x10, v.amp_mg); //only shown in "led mode vib"
		analysed = true;
	}
	if (!commands_DumpStep(&block)) //false: no dump, or dump finished
	{
		accel_Release(); //buffer back to the sampler
		analysed = false; //the next one is new
	}
}

static void screen_Draw(void)
{
	char text[TEXT_LEN]; //one line of text
	rtc_time_t t; //time read from the DS1307
	vib_result_t v; //last vibration analysis

	oled_Clear(); //redraw everything from scratch

	if (rtc_ok && ds1307_GetTime(&t))
	{
		(void)snprintf(text, sizeof text, "%02u/%02u/20%02u", t.date, t.month, t.year);
		oled_WriteString(0U, 0U, text, OLED_FONT_SMALL); //date
		(void)snprintf(text, sizeof text, "%02u:%02u:%02u", t.hours, t.minutes, t.seconds);
		oled_WriteString(16U, 1U, text, OLED_FONT_BIG); //time, pages 1-2 (8 chars x 12 px = 96 px, centered)
	}
	else
	{
		oled_WriteString(0U, 0U, "RTC: no answer", OLED_FONT_SMALL);
	}

	vib_Get(&v);
	if (!adxl_ok)
	{
		oled_WriteString(0U, 4U, "Freq:  -- (no ACC)", OLED_FONT_SMALL);
	}
	else if (v.valid)
	{
		(void)snprintf(text, sizeof text, "Freq: %3u.%u Hz  %c", v.freq_x10 / 10U, v.freq_x10 % 10U,
		               (char)('X' + v.axis)); //234 -> " 23.4", axis letter
		oled_WriteString(0U, 4U, text, OLED_FONT_SMALL);
	}
	else
	{
		oled_WriteString(0U, 4U, "Freq:   -- Hz", OLED_FONT_SMALL); //no vibration found
	}
	(void)snprintf(text, sizeof text, "Amp:  %2u.%02u g", v.amp_mg / 1000U, (v.amp_mg % 1000U) / 10U); //350 mg -> 0.35
	oled_WriteString(0U, 5U, text, OLED_FONT_SMALL);

	(void)snprintf(text, sizeof text, "LED: %s", strip_ModeName(strip_GetMode())); //changed by "led mode"
	oled_WriteString(0U, 6U, text, OLED_FONT_SMALL);

	(void)snprintf(text, sizeof text, "RTC %s  ACC %s", rtc_ok ? "ok" : "--", adxl_ok ? "ok" : "--");
	oled_WriteString(0U, 7U, text, OLED_FONT_SMALL);

	if (!oled_Update()) //blocking: ~93 ms at 100 kHz
	{
		oled_error = i2c2_GetError(); //keep the code, the blinky keeps running
	}
}
