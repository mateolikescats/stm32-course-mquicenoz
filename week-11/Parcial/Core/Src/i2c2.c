/**
 ******************************************************************************
 * @file           : i2c2.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : I2C2 bus, 100 kHz, PB10 SCL / PB9 SDA, blocking mode.
 ******************************************************************************
 *** DESCRIPTION

 Only this file touches I2C2. The devices on the bus (OLED, later DS1307) call
 i2c2_Write() with their own address; they never see the HAL handle.

 ***ONE WRITE ON THE WIRE (what HAL_I2C_Mem_Write sends)

   S | addr7<<1 + W | ACK | reg | ACK | data0 | ACK | ... | dataN | ACK | P
       0x3C<<1 = 0x78         ^
                              for the OLED this is the control byte:
                              0x00 = commands follow, 0x40 = pixels follow

 Each byte takes 9 clocks (8 bits + ACK): at 100 kHz, 90 us per byte.
 A full OLED frame (1024 B) takes about 93 ms. The CPU waits that long
 because the transfer is blocking. A later step moves it to DMA.

 ***WHY 100 kHz

 The DS1307 (step 5) is a 100 kHz-only device, and it shares this bus.

 ***PINS (STM32F411 datasheet, alternate function table)

   PB10 = I2C2_SCL (AF4)    PB9 = I2C2_SDA (AF9, not AF4: AF4 on PB9 is I2C1)
   Open-drain: the pins only pull low. The pull-up resistors on the OLED
   module (to its VCC = 3.3 V) give the high level.
 */

#include "stm32f4xx_hal.h"
#include "i2c2.h"
#include "system.h"

//Constants
#define I2C2_SPEED_HZ    100000U //standard mode
#define I2C2_TIMEOUT_MS  200U //a full OLED frame needs ~93 ms
#define I2C2_READY_TRIES 2U //attempts of IsDeviceReady

//Handles (static: only this file can touch it)
static I2C_HandleTypeDef hi2c2;

//Hardware
void i2c2_Init(void)
{
	hi2c2.Instance = I2C2; //select
	hi2c2.Init.ClockSpeed = I2C2_SPEED_HZ; //100 kHz, computed by the HAL from PCLK1 = 50 MHz
	hi2c2.Init.DutyCycle = I2C_DUTYCYCLE_2; //only used in fast mode (400 kHz)
	hi2c2.Init.OwnAddress1 = 0U; //we are master, no own address
	hi2c2.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT; //7-bit addresses
	hi2c2.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE; //not used as slave
	hi2c2.Init.OwnAddress2 = 0U; //not used
	hi2c2.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE; //not used
	hi2c2.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE; //slaves may stretch the clock
	if (HAL_I2C_Init(&hi2c2) != HAL_OK) //calls HAL_I2C_MspInit() before writing the registers
	{
		Error_Handler(); //checks error
	}
}

void HAL_I2C_MspInit(I2C_HandleTypeDef *hi2c) //replaces the HAL's weak empty version
{
	GPIO_InitTypeDef gpio = {0}; //pin settings

	if (hi2c->Instance != I2C2)
	{
		return; //I2C1 (ADXL345) will get its own branch in step 7
	}

	/*1. Clocks*/
	__HAL_RCC_GPIOB_CLK_ENABLE(); //PB10, PB9
	__HAL_RCC_I2C2_CLK_ENABLE(); //I2C2 is on APB1

	/*2. PB10 SCL (AF4)*/
	gpio.Pin = GPIO_PIN_10; //SCL
	gpio.Mode = GPIO_MODE_AF_OD; //open-drain: I2C devices only pull the line low
	gpio.Pull = GPIO_NOPULL; //pull-ups are on the OLED module
	gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH; //sharp falling edges
	gpio.Alternate = GPIO_AF4_I2C2; //AF4 on PB10
	HAL_GPIO_Init(GPIOB, &gpio); //Initialization

	/*3. PB9 SDA (AF9)*/
	gpio.Pin = GPIO_PIN_9; //SDA
	gpio.Alternate = GPIO_AF9_I2C2; //AF9 on PB9 (AF4 would be I2C1_SDA)
	HAL_GPIO_Init(GPIOB, &gpio); //Initialization
}

//Actions
bool i2c2_IsReady(uint8_t addr7)
{
	return (HAL_I2C_IsDeviceReady(&hi2c2, (uint16_t)(addr7 << 1), I2C2_READY_TRIES, I2C2_TIMEOUT_MS) == HAL_OK); //ACK = present
}

bool i2c2_Write(uint8_t addr7, uint8_t reg, const uint8_t *data, uint16_t size)
{
	HAL_StatusTypeDef status; //result of the transfer

	status = HAL_I2C_Mem_Write(&hi2c2, (uint16_t)(addr7 << 1), reg, I2C_MEMADD_SIZE_8BIT,
	                           (uint8_t *)data, size, I2C2_TIMEOUT_MS); //HAL wants a non-const pointer, it only reads
	return (status == HAL_OK); //false: NACK, bus error or timeout (see i2c2_GetError)
}

bool i2c2_Read(uint8_t addr7, uint8_t reg, uint8_t *data, uint16_t size)
{
	HAL_StatusTypeDef status; //result of the transfer

	status = HAL_I2C_Mem_Read(&hi2c2, (uint16_t)(addr7 << 1), reg, I2C_MEMADD_SIZE_8BIT,
	                          data, size, I2C2_TIMEOUT_MS); //write the register pointer, then repeated START and read
	return (status == HAL_OK); //false: NACK, bus error or timeout (see i2c2_GetError)
}

uint32_t i2c2_GetError(void)
{
	return HAL_I2C_GetError(&hi2c2); //0x04 = AF (no ACK: wrong address or not connected)
}
