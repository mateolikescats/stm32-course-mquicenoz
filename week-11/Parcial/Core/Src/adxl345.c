/**
 ******************************************************************************
 * @file           : adxl345.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : ADXL345 accelerometer: ID, range, rate, DATA_READY on
 *                   INT1, and blocking X/Y/Z reads for the commands.
 ******************************************************************************
 *** DESCRIPTION

 Three registers are enough to prove the chip works:

   0x00 DEVID      always 0xE5             -> "is it really an ADXL345?"
   0x2D POWER_CTL  bit 3 Measure = 1        -> leaves standby, starts sampling
   0x32..0x37      X0 X1 Y0 Y1 Z0 Z1        -> 3 signed 16-bit values, LSB first
   0x2E INT_ENABLE bit 7 DATA_READY = 1     -> interrupt when a new sample is ready
   0x2F INT_MAP    bit 7 DATA_READY = 0     -> that interrupt goes out on INT1
   DATA_READY stays high until X/Y/Z are read: reading the data clears it.

 Default range is +-2 g, 10 bits: ~3.9 mg per count, so 1 g = ~256 counts.
 Lying flat on the table:  X ~ 0, Y ~ 0, Z ~ +256 (gravity).

 ***WIRING (GY-291 module, I2C mode)

   VCC -> 3V3    GND -> GND    SCL -> PB6    SDA -> PB7
   CS  -> 3V3 (high = I2C mode, low = SPI mode)
   SDO -> GND (address 0x53)    INT1 -> PA0 (EXTI0, step 7: accel.c)
 */

#include "adxl345.h"
#include "i2c1.h"

//Registers
#define ADXL_REG_DEVID       0x00U
#define ADXL_REG_BW_RATE     0x2CU //bits 3-0: output data rate code
#define ADXL_REG_POWER_CTL   0x2DU
#define ADXL_REG_DATA_FORMAT 0x31U //bit 3 FULL_RES, bits 1-0 range
#define ADXL_REG_INT_ENABLE  0x2EU //bit 7: DATA_READY
#define ADXL_REG_INT_MAP     0x2FU //bit = 0 -> INT1, bit = 1 -> INT2
#define ADXL_INT_DATA_READY  0x80U //bit 7 in INT_ENABLE and INT_MAP
#define ADXL_MEASURE         0x08U //POWER_CTL bit 3
#define ADXL_FULL_RES        0x08U //DATA_FORMAT bit 3: 3.9 mg/count in every range

/* Output data rate codes (BW_RATE bits 3-0). Each step doubles the rate.
   1 kHz does not exist: the closest are 800 and 1600 Hz. */
static const uint16_t adxl_rates_hz[6] = {100U, 200U, 400U, 800U, 1600U, 3200U};
#define ADXL_RATE_CODE_100HZ 0x0AU //code of adxl_rates_hz[0]; +1 per entry

//State, for the screen, the commands and the debugger
static uint8_t adxl_id = 0U; //last ID read
static uint8_t adxl_range_g = 2U; //current range
static uint16_t adxl_rate_hz = 100U; //current output data rate (reset value)

//Hardware
bool adxl_Init(void)
{
	uint8_t value = ADXL_MEASURE; //POWER_CTL value

	adxl_id = 0U; //nothing read yet
	if (!i2c1_Read(ADXL_ADDR, ADXL_REG_DEVID, &adxl_id, 1U))
	{
		return false; //no ACK: wiring, CS not high, or address 0x1D
	}
	if (adxl_id != ADXL_DEVID)
	{
		return false; //something answered, but it is not an ADXL345
	}
	if (!adxl_SetRange(2U)) //full resolution, +-2 g
	{
		return false;
	}
	return i2c1_Write(ADXL_ADDR, ADXL_REG_POWER_CTL, &value, 1U); //standby -> measure
}

uint8_t adxl_GetId(void)
{
	return adxl_id;
}

bool adxl_ReadId(uint8_t *id)
{
	return i2c1_Read(ADXL_ADDR, ADXL_REG_DEVID, id, 1U); //0xE5 every time
}

//Settings
bool adxl_SetRange(uint8_t g)
{
	uint8_t code; //DATA_FORMAT bits 1-0

	switch (g)
	{
	case 2U:  code = 0U; break;
	case 4U:  code = 1U; break;
	case 8U:  code = 2U; break;
	case 16U: code = 3U; break;
	default:  return false; //not a valid range
	}
	uint8_t value = (uint8_t)(ADXL_FULL_RES | code); //full resolution keeps 3.9 mg/count
	if (!i2c1_Write(ADXL_ADDR, ADXL_REG_DATA_FORMAT, &value, 1U))
	{
		return false;
	}
	adxl_range_g = g;
	return true;
}

uint8_t adxl_GetRange(void)
{
	return adxl_range_g;
}

bool adxl_SetRate(uint16_t hz)
{
	for (uint8_t i = 0U; i < 6U; i++)
	{
		if (adxl_rates_hz[i] == hz)
		{
			uint8_t code = (uint8_t)(ADXL_RATE_CODE_100HZ + i); //0x0A..0x0F
			if (!i2c1_Write(ADXL_ADDR, ADXL_REG_BW_RATE, &code, 1U))
			{
				return false;
			}
			adxl_rate_hz = hz;
			return true;
		}
	}
	return false; //not one of the 6 rates
}

uint16_t adxl_GetRate(void)
{
	return adxl_rate_hz;
}

bool adxl_SetDataReady(bool enable)
{
	uint8_t map = 0x00U; //every interrupt to INT1
	uint8_t on = enable ? ADXL_INT_DATA_READY : 0x00U; //only DATA_READY, or none

	if (!i2c1_Write(ADXL_ADDR, ADXL_REG_INT_MAP, &map, 1U)) //map first, then enable
	{
		return false;
	}
	return i2c1_Write(ADXL_ADDR, ADXL_REG_INT_ENABLE, &on, 1U);
}

//Actions
bool adxl_ReadXYZ(int16_t *x, int16_t *y, int16_t *z)
{
	uint8_t raw[6]; //X0 X1 Y0 Y1 Z0 Z1

	if (!i2c1_Read(ADXL_ADDR, ADXL_REG_DATAX0, raw, sizeof raw)) //one burst: the 6 bytes belong to the same sample
	{
		return false;
	}
	*x = (int16_t)(((uint16_t)raw[1] << 8) | raw[0]); //LSB first
	*y = (int16_t)(((uint16_t)raw[3] << 8) | raw[2]);
	*z = (int16_t)(((uint16_t)raw[5] << 8) | raw[4]);
	return true;
}
