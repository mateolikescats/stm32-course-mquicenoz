/**
 ******************************************************************************
 * @file           : i2c1.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : I2C1 bus, 400 kHz, PB6 SCL / PB7 SDA. Blocking calls for
 *                   commands, one interrupt read for the sampler (step 7).
 ******************************************************************************
 *** DESCRIPTION

 Same idea as i2c2.c, but a second, separate bus for the ADXL345:

   I2C2 (100 kHz): OLED 0x3C + DS1307 0x68   <- slow devices, big OLED frames
   I2C1 (400 kHz): ADXL345 0x53              <- samples must not wait for the OLED

 ***PINS (STM32F411 datasheet, alternate function table)

   PB6 = I2C1_SCL (AF4)    PB7 = I2C1_SDA (AF4)
   Open-drain. The GY-291 module has its own pull-ups; the internal ~40 kohm
   pull-ups are enabled too, only as a backup.

 ***WHY THE PINS ARE SET HERE AND NOT IN HAL_I2C_MspInit

 The HAL has ONE HAL_I2C_MspInit() for every I2C instance and it already lives
 in i2c2.c. Instead of mixing both buses in that file, i2c1_Init() turns on its
 own clocks and pins first, then calls HAL_I2C_Init(). HAL_I2C_MspInit() sees
 I2C1 and returns without doing anything.
 */

#include "stm32f4xx_hal.h"
#include "i2c1.h"
#include "system.h"

//Constants
#define I2C1_SPEED_HZ    400000U //fast mode: the ADXL345 supports it
#define I2C1_TIMEOUT_MS  20U //a 6-byte read takes ~0.2 ms
#define I2C1_READY_TRIES 2U //attempts of IsDeviceReady

//Handles (static: only this file can touch it)
static I2C_HandleTypeDef hi2c1;

//Hardware
void i2c1_Init(void)
{
	GPIO_InitTypeDef gpio = {0}; //pin settings

	/*1. Clocks*/
	__HAL_RCC_GPIOB_CLK_ENABLE(); //PB6, PB7
	__HAL_RCC_I2C1_CLK_ENABLE(); //I2C1 is on APB1

	/*2. PB6 SCL + PB7 SDA, both AF4*/
	gpio.Pin = GPIO_PIN_6 | GPIO_PIN_7; //SCL, SDA
	gpio.Mode = GPIO_MODE_AF_OD; //open-drain: devices only pull low
	gpio.Pull = GPIO_PULLUP; //backup, the module has stronger pull-ups
	gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH; //sharp edges at 400 kHz
	gpio.Alternate = GPIO_AF4_I2C1; //AF4 on both pins
	HAL_GPIO_Init(GPIOB, &gpio); //Initialization

	/*3. Peripheral*/
	hi2c1.Instance = I2C1; //select
	hi2c1.Init.ClockSpeed = I2C1_SPEED_HZ; //400 kHz from PCLK1 = 50 MHz
	hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2; //fast mode: SCL low/high = 2
	hi2c1.Init.OwnAddress1 = 0U; //we are master
	hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT; //7-bit addresses
	hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE; //not used
	hi2c1.Init.OwnAddress2 = 0U; //not used
	hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE; //not used
	hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE; //slaves may stretch the clock
	if (HAL_I2C_Init(&hi2c1) != HAL_OK)
	{
		Error_Handler(); //checks error
	}

	/*4. Interrupts, for i2c1_ReadIT (step 7). The blocking functions do not use them*/
	HAL_NVIC_SetPriority(I2C1_EV_IRQn, 1, 0); //above USART2 (2): a sample must not wait
	HAL_NVIC_EnableIRQ(I2C1_EV_IRQn); //events: START sent, address ACK, byte received...
	HAL_NVIC_SetPriority(I2C1_ER_IRQn, 1, 0);
	HAL_NVIC_EnableIRQ(I2C1_ER_IRQn); //errors: no ACK, bus error, arbitration lost
}

//Actions
bool i2c1_IsReady(uint8_t addr7)
{
	return (HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t)(addr7 << 1), I2C1_READY_TRIES, I2C1_TIMEOUT_MS) == HAL_OK); //ACK = present
}

bool i2c1_Write(uint8_t addr7, uint8_t reg, const uint8_t *data, uint16_t size)
{
	return (HAL_I2C_Mem_Write(&hi2c1, (uint16_t)(addr7 << 1), reg, I2C_MEMADD_SIZE_8BIT,
	                          (uint8_t *)data, size, I2C1_TIMEOUT_MS) == HAL_OK); //HAL wants non-const, it only reads
}

bool i2c1_Read(uint8_t addr7, uint8_t reg, uint8_t *data, uint16_t size)
{
	return (HAL_I2C_Mem_Read(&hi2c1, (uint16_t)(addr7 << 1), reg, I2C_MEMADD_SIZE_8BIT,
	                         data, size, I2C1_TIMEOUT_MS) == HAL_OK); //register pointer, repeated START, read
}

bool i2c1_ReadIT(uint8_t addr7, uint8_t reg, uint8_t *data, uint16_t size)
{
	return (HAL_I2C_Mem_Read_IT(&hi2c1, (uint16_t)(addr7 << 1), reg, I2C_MEMADD_SIZE_8BIT,
	                            data, size) == HAL_OK); //returns at once; the end comes as HAL_I2C_MemRxCpltCallback
}

bool i2c1_IsIdle(void)
{
	return HAL_I2C_GetState(&hi2c1) == HAL_I2C_STATE_READY; //no transfer running
}

uint32_t i2c1_GetError(void)
{
	return HAL_I2C_GetError(&hi2c1); //0x04 = AF (no ACK)
}

//Interrupt handlers: the HAL state machine moves the transfer one step each time
void I2C1_EV_IRQHandler(void)
{
	HAL_I2C_EV_IRQHandler(&hi2c1);
}

void I2C1_ER_IRQHandler(void)
{
	HAL_I2C_ER_IRQHandler(&hi2c1);
}
