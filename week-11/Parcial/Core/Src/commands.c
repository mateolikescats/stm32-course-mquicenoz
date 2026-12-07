/**
 ******************************************************************************
 * @file           : commands.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : What each command does. Each handler writes its answer
 *                   into 'reply' (no final line ending).
 ******************************************************************************
 *** DESCRIPTION

 uart2.c only moves bytes, cmd_parser.c turns a line into words, this file
 decides. It never touches registers: the hardware lives in the drivers
 (blinky, ds1307, adxl345, accel, vib, strip, mco, i2c1, i2c2).

 Most commands are a group + a subcommand: "rtc time", "led color 255 0 0".
 argv[0] is the subcommand, argv[1..] its values.

 ***I2C1 IS SHARED WITH THE SAMPLER

 The sampler (accel.c) reads I2C1 by interrupts 800 times per second. A
 blocking command on I2C1 (acc id/range/freq, i2c scan) first stops it,
 does its transfer and starts it again: acc_Pause() / acc_Resume().

 ***ACC DUMP

 512 lines do not fit in one reply (480 bytes), so "acc dump" only asks for
 it. The main loop calls commands_DumpStep() with each full buffer; it
 sends a few lines each time, only as many as fit in the UART queue, and
 keeps the buffer until the last line (the sampler uses the other one).

 ***COMMAND TABLE

 +-----------------------------+-----------------------------------------+
 | You type                    | What it does                            |
 +-----------------------------+-----------------------------------------+
 | help                        | list of commands                        |
 | info                        | uptime, SYSCLK, blink period            |
 | blink [ms]                  | show / set the blinky toggle period     |
 | rtc time | rtc date         | read the DS1307                         |
 | rtc settime 14:32:10        | set the time (24 h)                     |
 | rtc setdate 06/12/26        | set the date (dd/mm/yy)                 |
 | acc id                      | read DEVID (0xE5)                       |
 | acc xyz                     | newest sample: raw counts and mg        |
 | acc stat                    | rate set / measured, samples, lost      |
 | acc vib                     | last analysis: frequency, amplitude     |
 | acc range [2|4|8|16]        | show / set the range in g               |
 | acc freq [100..3200]        | show / set the output data rate in Hz   |
 | acc dump                    | next full buffer: 512 lines "i x y z"   |
 | led mode [off|on|axis|vib]  | strip mode (axis = standby, at reset)   |
 | led color R G B             | color, 0..255 each                      |
 | led bright [0..255]         | show / set the brightness               |
 | led count [0..3]            | show / set how many LEDs are lit        |
 | i2c scan                    | addresses that answer on I2C1 and I2C2  |
 | mco                         | MCO1 state: source, prescaler, Hz       |
 | mco src [hsi|lse|pll]       | MCO1 source on PA8                      |
 | mco pre [1..5]              | MCO1 prescaler                          |
 +-----------------------------+-----------------------------------------+
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "commands.h"
#include "blinky.h"
#include "ds1307.h"
#include "adxl345.h"
#include "strip.h"
#include "ws2812.h"
#include "i2c1.h"
#include "i2c2.h"
#include "mco.h"
#include "accel.h"
#include "vib.h"
#include "uart2.h"

#define PARSE_MAX_VALUE 1000000U //stop before uint32_t could overflow
#define I2C_FIRST_ADDR  0x08U //0x00..0x07 are reserved addresses
#define I2C_LAST_ADDR   0x77U //0x78..0x7F are reserved addresses
#define DUMP_LINE_MAX   32U //"511 -32768 -32768 -32768\r\n" = 27 + margin

//acc dump state (main loop only)
static bool dump_requested = false; //"acc dump" typed, waiting for a full buffer
static uint16_t dump_line = 0U; //next sample to print

//Functions: helpers
static bool parse_u32(const char *text, uint32_t *value); //"123" -> 123, rejects anything else
static bool parse_u8(const char *text, uint8_t *value); //same, but 0..255
static bool is_word(const char *text, const char *word); //strcmp == 0
static bool acc_Pause(void); //stops the sampler, returns if it was running
static void acc_Resume(bool was_running); //starts it again if it was running

//Functions: one per command group
static void cmd_help(char *reply, size_t size);
static void cmd_info(char *reply, size_t size);
static void cmd_blink(const cmd_t *cmd, char *reply, size_t size);
static void cmd_rtc(const cmd_t *cmd, char *reply, size_t size);
static void cmd_acc(const cmd_t *cmd, char *reply, size_t size);
static void cmd_led(const cmd_t *cmd, char *reply, size_t size);
static void cmd_i2c(const cmd_t *cmd, char *reply, size_t size);
static void cmd_mco(const cmd_t *cmd, char *reply, size_t size);

//one switch, direct calls: no function pointers (Power of 10, rule 9)
void commands_execute(const cmd_t *cmd, char *reply, size_t reply_size)
{
	if (cmd->too_many_args) //checked first, for every command
	{
		(void)snprintf(reply, reply_size, "error: too many arguments");
		return;
	}

	switch (cmd->id)
	{
	case CMD_HELP:  cmd_help(reply, reply_size); break;
	case CMD_INFO:  cmd_info(reply, reply_size); break;
	case CMD_BLINK: cmd_blink(cmd, reply, reply_size); break;
	case CMD_RTC:   cmd_rtc(cmd, reply, reply_size); break;
	case CMD_ACC:   cmd_acc(cmd, reply, reply_size); break;
	case CMD_LED:   cmd_led(cmd, reply, reply_size); break;
	case CMD_I2C:   cmd_i2c(cmd, reply, reply_size); break;
	case CMD_MCO:   cmd_mco(cmd, reply, reply_size); break;
	case CMD_UNKNOWN:
	default:
		(void)snprintf(reply, reply_size, "error: unknown command '%s' (type help)", cmd->name);
		break;
	}
}

//help: list of commands (several lines in one reply)
static void cmd_help(char *reply, size_t size)
{
	(void)snprintf(reply, size,
	               "help | info | blink [ms]\r\n"
	               "rtc time | rtc date | rtc settime hh:mm:ss | rtc setdate dd/mm/yy\r\n"
	               "acc id | xyz | stat | vib | range [2|4|8|16] | freq [100..3200] | dump\r\n"
	               "led mode [off|on|axis|vib] | led color R G B | led bright [0..255] | led count [0..%u]\r\n"
	               "i2c scan | mco | mco src [hsi|lse|pll] | mco pre [1..5]",
	               (unsigned)WS2812_COUNT);
}

//info: time since reset, system clock, blinky period
static void cmd_info(char *reply, size_t size)
{
	(void)snprintf(reply, size, "uptime %lu ms, sysclk %lu MHz, blink %lu ms",
	               (unsigned long)HAL_GetTick(),
	               (unsigned long)(HAL_RCC_GetSysClockFreq() / 1000000U),
	               (unsigned long)blinky_GetPeriod());
}

//blink [ms]: alone shows the period, with a number sets it
static void cmd_blink(const cmd_t *cmd, char *reply, size_t size)
{
	uint32_t ms = 0U;

	if (cmd->argc == 0U)
	{
		(void)snprintf(reply, size, "blink %lu ms", (unsigned long)blinky_GetPeriod());
	}
	else if ((cmd->argc != 1U) || !parse_u32(cmd->argv[0], &ms))
	{
		(void)snprintf(reply, size, "usage: blink <ms>");
	}
	else if (!blinky_SetPeriod(ms)) //blinky.c owns the limits
	{
		(void)snprintf(reply, size, "error: blink accepts %lu to %lu ms",
		               (unsigned long)BLINKY_MIN_MS, (unsigned long)BLINKY_MAX_MS);
	}
	else
	{
		(void)snprintf(reply, size, "ok: blink %lu ms", (unsigned long)ms);
	}
}

//rtc time | date | settime hh mm ss | setdate dd mm yy  (':' and '/' are separators)
static void cmd_rtc(const cmd_t *cmd, char *reply, size_t size)
{
	rtc_time_t t; //what the DS1307 holds
	uint8_t a = 0U, b = 0U, c = 0U; //the three numbers of settime / setdate

	if (cmd->argc == 0U)
	{
		(void)snprintf(reply, size, "usage: rtc time | date | settime hh:mm:ss | setdate dd/mm/yy");
	}
	else if (is_word(cmd->argv[0], "time") || is_word(cmd->argv[0], "date"))
	{
		if (!ds1307_GetTime(&t))
		{
			(void)snprintf(reply, size, "error: DS1307 does not answer");
		}
		else if (is_word(cmd->argv[0], "time"))
		{
			(void)snprintf(reply, size, "%02u:%02u:%02u", t.hours, t.minutes, t.seconds);
		}
		else
		{
			(void)snprintf(reply, size, "%02u/%02u/20%02u", t.date, t.month, t.year);
		}
	}
	else if ((is_word(cmd->argv[0], "settime") || is_word(cmd->argv[0], "setdate")) && (cmd->argc == 4U))
	{
		if (!parse_u8(cmd->argv[1], &a) || !parse_u8(cmd->argv[2], &b) || !parse_u8(cmd->argv[3], &c))
		{
			(void)snprintf(reply, size, "error: numbers only");
		}
		else if (is_word(cmd->argv[0], "settime"))
		{
			if (ds1307_SetTime(a, b, c)) //checks 0..23, 0..59, 0..59
			{
				(void)snprintf(reply, size, "ok: time %02u:%02u:%02u", a, b, c);
			}
			else
			{
				(void)snprintf(reply, size, "error: time out of range or DS1307 does not answer");
			}
		}
		else
		{
			if (ds1307_SetDate(a, b, c)) //checks 1..31, 1..12, 0..99
			{
				(void)snprintf(reply, size, "ok: date %02u/%02u/20%02u", a, b, c);
			}
			else
			{
				(void)snprintf(reply, size, "error: date out of range or DS1307 does not answer");
			}
		}
	}
	else
	{
		(void)snprintf(reply, size, "usage: rtc time | date | settime hh:mm:ss | setdate dd/mm/yy");
	}
}

//acc id | xyz | stat | vib | range [g] | freq [hz] | dump
static void cmd_acc(const cmd_t *cmd, char *reply, size_t size)
{
	uint32_t value = 0U; //number typed by the user
	uint8_t id = 0U;
	acc_sample_t s; //newest sample
	vib_result_t v; //last analysis
	bool was_running; //sampler state before a blocking access
	bool ok; //result of the blocking access

	if (cmd->argc == 0U)
	{
		(void)snprintf(reply, size, "usage: acc id | xyz | stat | vib | range [2|4|8|16] | freq [100..3200] | dump");
	}
	else if (is_word(cmd->argv[0], "id"))
	{
		was_running = acc_Pause();
		ok = adxl_ReadId(&id);
		acc_Resume(was_running);
		if (ok)
		{
			(void)snprintf(reply, size, "id 0x%02X (%s)", id, (id == ADXL_DEVID) ? "ADXL345" : "not ADXL345");
		}
		else
		{
			(void)snprintf(reply, size, "error: ADXL345 does not answer");
		}
	}
	else if (is_word(cmd->argv[0], "xyz"))
	{
		accel_GetLatest(&s); //the sampler has it already: no I2C here
		(void)snprintf(reply, size, "raw %d %d %d | mg %ld %ld %ld", s.x, s.y, s.z,
		               ((long)s.x * ADXL_MG_PER_COUNT_X10) / 10L, //3.9 mg per count
		               ((long)s.y * ADXL_MG_PER_COUNT_X10) / 10L,
		               ((long)s.z * ADXL_MG_PER_COUNT_X10) / 10L);
	}
	else if (is_word(cmd->argv[0], "stat"))
	{
		(void)snprintf(reply, size, "%s, rate %u Hz set / %lu Hz measured, samples %lu, lost %lu, i2c errors %lu",
		               accel_IsRunning() ? "sampling" : "stopped", adxl_GetRate(),
		               (unsigned long)accel_GetMeasuredHz(), (unsigned long)accel_GetCount(),
		               (unsigned long)accel_GetLost(), (unsigned long)accel_GetErrors());
	}
	else if (is_word(cmd->argv[0], "vib"))
	{
		vib_Get(&v);
		if (v.valid)
		{
			(void)snprintf(reply, size, "vib %u.%u Hz, %u mg, axis %c", v.freq_x10 / 10U, v.freq_x10 % 10U,
			               v.amp_mg, (char)('X' + v.axis));
		}
		else
		{
			(void)snprintf(reply, size, "vib: none (%u mg, below noise or < 1 cycle)", v.amp_mg);
		}
	}
	else if (is_word(cmd->argv[0], "range"))
	{
		if (cmd->argc == 1U)
		{
			(void)snprintf(reply, size, "range +-%u g", adxl_GetRange());
			return;
		}
		was_running = acc_Pause();
		ok = parse_u32(cmd->argv[1], &value) && (value <= 16U) && adxl_SetRange((uint8_t)value);
		acc_Resume(was_running);
		if (ok)
		{
			(void)snprintf(reply, size, "ok: range +-%u g", adxl_GetRange());
		}
		else
		{
			(void)snprintf(reply, size, "error: range accepts 2, 4, 8 or 16");
		}
	}
	else if (is_word(cmd->argv[0], "freq"))
	{
		if (cmd->argc == 1U)
		{
			(void)snprintf(reply, size, "freq %u Hz", adxl_GetRate());
			return;
		}
		was_running = acc_Pause();
		ok = parse_u32(cmd->argv[1], &value) && (value <= 3200U) && adxl_SetRate((uint16_t)value);
		acc_Resume(was_running);
		if (ok)
		{
			(void)snprintf(reply, size, "ok: freq %u Hz%s", adxl_GetRate(),
			               (adxl_GetRate() < 200U) ? " (Nyquist 50 Hz: vibration above it is wrong)" : "");
		}
		else
		{
			(void)snprintf(reply, size, "error: freq accepts 100, 200, 400, 800, 1600 or 3200");
		}
	}
	else if (is_word(cmd->argv[0], "dump"))
	{
		if (!accel_IsRunning())
		{
			(void)snprintf(reply, size, "error: sampler stopped (ADXL345 missing?)");
		}
		else
		{
			dump_requested = true; //the main loop prints the next full buffer
			dump_line = 0U;
			(void)snprintf(reply, size, "dump: next full buffer, %u samples at %u Hz",
			               (unsigned)ACC_BUF_LEN, adxl_GetRate());
		}
	}
	else
	{
		(void)snprintf(reply, size, "usage: acc id | xyz | stat | vib | range [2|4|8|16] | freq [100..3200] | dump");
	}
}

bool commands_DumpStep(const acc_block_t *block)
{
	char text[DUMP_LINE_MAX]; //one line

	if (!dump_requested)
	{
		return false; //no dump: the buffer can go back
	}

	if (dump_line == 0U)
	{
		uart2_SendText("--- acc dump: i x y z (counts, 3.9 mg) ---\r\n");
	}
	while ((dump_line < ACC_BUF_LEN) && (uart2_TxFree() >= DUMP_LINE_MAX)) //only what fits now: never wait
	{
		(void)snprintf(text, sizeof text, "%u %d %d %d\r\n", dump_line,
		               block->x[dump_line], block->y[dump_line], block->z[dump_line]); //same index in the 3 arrays
		uart2_SendText(text);
		dump_line++;
	}
	if (dump_line < ACC_BUF_LEN)
	{
		return true; //more lines next time: keep the buffer
	}

	uart2_SendText("--- end of dump ---\r\n> ");
	dump_requested = false;
	dump_line = 0U;
	return false; //done: the buffer can go back
}

bool commands_DumpBusy(void)
{
	return dump_requested && (dump_line > 0U);
}

//led mode [off|on|axis|vib] | color R G B | bright [0..255] | count [0..N]
static void cmd_led(const cmd_t *cmd, char *reply, size_t size)
{
	uint8_t r = 0U, g = 0U, b = 0U; //color

	if (cmd->argc == 0U)
	{
		strip_GetColor(&r, &g, &b);
		(void)snprintf(reply, size, "led mode %s, color %u %u %u, bright %u, count %u",
		               strip_ModeName(strip_GetMode()), r, g, b, strip_GetBright(), strip_GetCount());
	}
	else if (is_word(cmd->argv[0], "mode"))
	{
		if (cmd->argc == 1U)
		{
			(void)snprintf(reply, size, "led mode %s", strip_ModeName(strip_GetMode()));
		}
		else if (is_word(cmd->argv[1], "off") || is_word(cmd->argv[1], "on") ||
		         is_word(cmd->argv[1], "axis") || is_word(cmd->argv[1], "vib"))
		{
			strip_mode_t mode = STRIP_OFF; //"off"
			if (is_word(cmd->argv[1], "on"))
			{
				mode = STRIP_ON;
			}
			else if (is_word(cmd->argv[1], "axis"))
			{
				mode = STRIP_AXIS;
			}
			else if (is_word(cmd->argv[1], "vib"))
			{
				mode = STRIP_VIB;
			}
			strip_SetMode(mode);
			(void)snprintf(reply, size, "ok: led mode %s", strip_ModeName(mode));
		}
		else
		{
			(void)snprintf(reply, size, "error: mode accepts off, on, axis or vib");
		}
	}
	else if (is_word(cmd->argv[0], "color"))
	{
		if ((cmd->argc == 4U) && parse_u8(cmd->argv[1], &r) && parse_u8(cmd->argv[2], &g) && parse_u8(cmd->argv[3], &b))
		{
			strip_SetColor(r, g, b);
			(void)snprintf(reply, size, "ok: led color %u %u %u%s", r, g, b,
			               (strip_GetMode() == STRIP_ON) ? "" : " (type 'led mode on' to see it)");
		}
		else
		{
			(void)snprintf(reply, size, "usage: led color R G B (0..255 each)");
		}
	}
	else if (is_word(cmd->argv[0], "bright"))
	{
		if (cmd->argc == 1U)
		{
			(void)snprintf(reply, size, "led bright %u", strip_GetBright());
		}
		else if (parse_u8(cmd->argv[1], &b))
		{
			strip_SetBright(b);
			(void)snprintf(reply, size, "ok: led bright %u", b);
		}
		else
		{
			(void)snprintf(reply, size, "error: bright accepts 0 to 255");
		}
	}
	else if (is_word(cmd->argv[0], "count"))
	{
		if (cmd->argc == 1U)
		{
			(void)snprintf(reply, size, "led count %u", strip_GetCount());
		}
		else if (parse_u8(cmd->argv[1], &g) && strip_SetCount(g))
		{
			(void)snprintf(reply, size, "ok: led count %u", g);
		}
		else
		{
			(void)snprintf(reply, size, "error: count accepts 0 to %u", (unsigned)WS2812_COUNT);
		}
	}
	else
	{
		(void)snprintf(reply, size, "usage: led mode [off|on|axis|vib] | color R G B | bright [0..255] | count [0..%u]",
		               (unsigned)WS2812_COUNT);
	}
}

//i2c scan: every address that answers ACK, on both buses
static void cmd_i2c(const cmd_t *cmd, char *reply, size_t size)
{
	size_t used = 0U; //characters already in reply
	int n; //characters written by the last snprintf

	bool was_running; //sampler state before the scan

	if ((cmd->argc != 1U) || !is_word(cmd->argv[0], "scan"))
	{
		(void)snprintf(reply, size, "usage: i2c scan");
		return;
	}

	was_running = acc_Pause(); //I2C1 must be free for IsDeviceReady
	n = snprintf(reply, size, "i2c1:");
	used = (n > 0) ? (size_t)n : 0U;
	for (uint8_t addr = I2C_FIRST_ADDR; addr <= I2C_LAST_ADDR; addr++)
	{
		if (i2c1_IsReady(addr) && (used < size))
		{
			n = snprintf(&reply[used], size - used, " %02X", addr); //expect 53 (ADXL345)
			used += (n > 0) ? (size_t)n : 0U;
		}
	}
	acc_Resume(was_running);
	if (used < size)
	{
		n = snprintf(&reply[used], size - used, " | i2c2:");
		used += (n > 0) ? (size_t)n : 0U;
	}
	for (uint8_t addr = I2C_FIRST_ADDR; addr <= I2C_LAST_ADDR; addr++)
	{
		if (i2c2_IsReady(addr) && (used < size))
		{
			n = snprintf(&reply[used], size - used, " %02X", addr); //expect 3C (OLED), 68 (DS1307)
			used += (n > 0) ? (size_t)n : 0U;
		}
	}
}

//mco | mco src [hsi|lse|pll] | mco pre [1..5]
static void cmd_mco(const cmd_t *cmd, char *reply, size_t size)
{
	uint8_t pre = 0U; //prescaler typed by the user
	bool ok = true; //the change was accepted

	if ((cmd->argc == 2U) && is_word(cmd->argv[0], "src"))
	{
		if (is_word(cmd->argv[1], "hsi"))
		{
			ok = mco_SetSource(MCO_HSI);
		}
		else if (is_word(cmd->argv[1], "lse"))
		{
			ok = mco_SetSource(MCO_LSE); //false if the crystal is not running
		}
		else if (is_word(cmd->argv[1], "pll"))
		{
			ok = mco_SetSource(MCO_PLL);
		}
		else
		{
			(void)snprintf(reply, size, "error: src accepts hsi, lse or pll");
			return;
		}
		if (!ok)
		{
			(void)snprintf(reply, size, "error: LSE not running (no LSERDY)");
			return;
		}
	}
	else if ((cmd->argc == 2U) && is_word(cmd->argv[0], "pre"))
	{
		if (!parse_u8(cmd->argv[1], &pre) || !mco_SetPrescaler(pre))
		{
			(void)snprintf(reply, size, "error: pre accepts %u to %u", MCO_PRE_MIN, MCO_PRE_MAX);
			return;
		}
	}
	else if (cmd->argc != 0U)
	{
		(void)snprintf(reply, size, "usage: mco | mco src [hsi|lse|pll] | mco pre [1..5]");
		return;
	}

	//no arguments, or a change that worked: show the state
	(void)snprintf(reply, size, "%smco %s / %u = %lu Hz on PA8 (LSE %s)",
	               (cmd->argc == 0U) ? "" : "ok: ",
	               mco_SourceName(mco_GetSource()), mco_GetPrescaler(),
	               (unsigned long)mco_GetFreq(), mco_LseReady() ? "ready" : "not ready");
}

//Helpers
static bool parse_u32(const char *text, uint32_t *value)
{
	uint32_t result = 0U;

	if (*text == '\0') //empty text is not a number
	{
		return false;
	}
	for (const char *p = text; *p != '\0'; p++)
	{
		if ((*p < '0') || (*p > '9')) //not a digit
		{
			return false;
		}
		result = (result * 10U) + (uint32_t)(*p - '0'); //shift left one digit, add the new one
		if (result > PARSE_MAX_VALUE) //too big, reject before it can overflow
		{
			return false;
		}
	}
	*value = result; //written only on success
	return true;
}

static bool parse_u8(const char *text, uint8_t *value)
{
	uint32_t result = 0U;

	if (!parse_u32(text, &result) || (result > 255U))
	{
		return false;
	}
	*value = (uint8_t)result;
	return true;
}

static bool is_word(const char *text, const char *word)
{
	return strcmp(text, word) == 0; //0 = equal strings
}

static bool acc_Pause(void)
{
	bool was_running = accel_IsRunning();

	if (was_running)
	{
		accel_Stop(); //waits for the interrupt read in progress
	}
	return was_running;
}

static void acc_Resume(bool was_running)
{
	if (was_running)
	{
		accel_Start(); //also clears a DATA_READY that stayed high meanwhile
	}
}
