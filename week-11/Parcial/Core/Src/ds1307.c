/**
 ******************************************************************************
 * @file           : ds1307.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : DS1307 RTC driver on I2C2 (time and date in BCD).
 ******************************************************************************
 *** DESCRIPTION

 The DS1307 counts by itself with a 32.768 kHz crystal. The STM32 only
 reads or writes its registers over I2C2 (shared with the OLED).

 ***REGISTERS (all values in BCD: 59 is stored as 0x59)

   0x00 seconds   bit 7 = CH (Clock Halt): 1 = oscillator stopped
   0x01 minutes
   0x02 hours     bit 6 = 12/24 mode (0 = 24 h)
   0x03 day of week (1..7, not used)
   0x04 date      0x05 month      0x06 year (00..99)
   0x08..0x3F 56 bytes of battery-backed RAM (not used)

 ***BCD

   Each decimal digit uses 4 bits:   47 -> 0100 0111 = 0x47
   to binary:  (0x47 >> 4) * 10 + (0x47 & 0x0F) = 4 * 10 + 7 = 47

 ***HARDWARE

   Tiny RTC: VCC -> 5V (the DS1307 needs 4.5-5.5 V), GND, SCL -> PB10,
   SDA -> PB9. Its 3.3 k pull-ups were removed: the bus is pulled up to
   3.3 V by the OLED module. CR2032 in the holder, D1 removed (no charging).
 */

#include "ds1307.h"
#include "i2c2.h"

//Registers
#define DS1307_REG_SECONDS 0x00U
#define DS1307_REG_DATE    0x04U
#define DS1307_CH_BIT      0x80U //seconds bit 7: Clock Halt

//BCD helpers
#define BCD_TO_BIN(b) ((uint8_t)((((b) >> 4) * 10U) + ((b) & 0x0FU))) //0x59 -> 59
#define BIN_TO_BCD(n) ((uint8_t)((((n) / 10U) << 4) | ((n) % 10U))) //59 -> 0x59

//Hardware
bool ds1307_Init(void)
{
	uint8_t seconds; //register 0x00

	if (!i2c2_IsReady(DS1307_ADDR) || !i2c2_Read(DS1307_ADDR, DS1307_REG_SECONDS, &seconds, 1U))
	{
		return false; //no ACK: 5 V supply, SCL/SDA, battery
	}
	if ((seconds & DS1307_CH_BIT) != 0U) //first power-up or battery lost: the clock is stopped
	{
		seconds &= (uint8_t)~DS1307_CH_BIT; //CH = 0 starts it, keeps the seconds value
		return i2c2_Write(DS1307_ADDR, DS1307_REG_SECONDS, &seconds, 1U);
	}
	return true; //already running
}

//Actions
bool ds1307_GetTime(rtc_time_t *t)
{
	uint8_t raw[7]; //registers 0x00..0x06

	if (!i2c2_Read(DS1307_ADDR, DS1307_REG_SECONDS, raw, sizeof raw)) //one burst: all fields from the same second
	{
		return false;
	}
	t->seconds = BCD_TO_BIN(raw[0] & 0x7FU); //without CH
	t->minutes = BCD_TO_BIN(raw[1] & 0x7FU);
	t->hours   = BCD_TO_BIN(raw[2] & 0x3FU); //24-hour mode: bits 5-0
	t->date    = BCD_TO_BIN(raw[4] & 0x3FU);
	t->month   = BCD_TO_BIN(raw[5] & 0x1FU);
	t->year    = BCD_TO_BIN(raw[6]);
	return true;
}

bool ds1307_SetTime(uint8_t hours, uint8_t minutes, uint8_t seconds)
{
	uint8_t raw[3]; //seconds, minutes, hours

	if ((hours > 23U) || (minutes > 59U) || (seconds > 59U))
	{
		return false; //invalid time
	}
	raw[0] = BIN_TO_BCD(seconds); //CH = 0: clock runs
	raw[1] = BIN_TO_BCD(minutes);
	raw[2] = BIN_TO_BCD(hours); //bit 6 = 0: 24-hour mode
	return i2c2_Write(DS1307_ADDR, DS1307_REG_SECONDS, raw, sizeof raw);
}

bool ds1307_SetDate(uint8_t date, uint8_t month, uint8_t year)
{
	uint8_t raw[3]; //date, month, year

	if ((date < 1U) || (date > 31U) || (month < 1U) || (month > 12U) || (year > 99U))
	{
		return false; //invalid date
	}
	raw[0] = BIN_TO_BCD(date);
	raw[1] = BIN_TO_BCD(month);
	raw[2] = BIN_TO_BCD(year);
	return i2c2_Write(DS1307_ADDR, DS1307_REG_DATE, raw, sizeof raw);
}
