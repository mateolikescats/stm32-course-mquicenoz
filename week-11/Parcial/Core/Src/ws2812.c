/**
 ******************************************************************************
 * @file           : ws2812.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : WS2812B strip over SPI1 MOSI (PB5), sent by DMA2 Stream3.
 ******************************************************************************
 *** DESCRIPTION

 The WS2812B has ONE data wire and no clock. Every bit is a pulse, and the
 WIDTH of the high part says if it is a 0 or a 1 (one bit = ~1.25 us):

   bit 0:  _|‾‾|________|_      short high (~0.3 us), long low
   bit 1:  _|‾‾‾‾‾|_____|_      long high (~0.6 us), short low

 Trick: SPI at 3.125 MHz sends one SPI bit every 0.32 us. Four SPI bits
 draw one WS2812 bit:

   WS2812 bit 0  ->  SPI 1000   high 0.32 us, low 0.96 us
   WS2812 bit 1  ->  SPI 1100   high 0.64 us, low 0.64 us

 So one color byte (8 bits) becomes 4 SPI bytes. Two color bits per SPI byte:

   color bits  00 -> 1000 1000 = 0x88     10 -> 1100 1000 = 0xC8
               01 -> 1000 1100 = 0x8C     11 -> 1100 1100 = 0xCC

 ***FRAME

   per LED : G R B (green first!), 3 bytes -> 12 SPI bytes
   then RESET : line low > 280 us -> 120 bytes of 0x00 = 307 us
   The strip "latches" the colors when it sees the reset.

 ***CLOCK

   SPI1 is on APB2 = 100 MHz. Prescaler /32 -> 3.125 MHz -> 0.32 us per bit.

 ***HARDWARE

   PB5 (SPI1_MOSI, AF5) -> SN74HCT245 A1 (pin 2) -> B1 (pin 18) -> DIN
   The HCT input sees 3.3 V as a "1" (VIH = 2.0 V) and outputs 5 V.
   The strip needs 5 V logic: its VIH is 0.7 x 5 V = 3.5 V > 3.3 V.

 ***DMA (step 9)

   SPI1_TX request = DMA2 Stream3 Channel3 (RM0383, DMA2 request mapping).

   ws2812_Set() --> ws2812_work[] (36 bytes, only RAM, any time)
   ws2812_Show() -- wait until the DMA is free (<= 0.5 ms) --> memcpy -->
                 ws2812_dma[] (36 bytes + 120 reset bytes) --DMA2 S3--> SPI1_DR --> PB5

   Two buffers: the DMA reads ws2812_dma[] while the CPU may already write
   the next colors into ws2812_work[]. A frame is 156 bytes x 2.56 us = 0.4 ms;
   the CPU only spends the time of the memcpy.
   ws2812_busy: set before the DMA starts, cleared by HAL_SPI_TxCpltCallback.

 +--------------------+-------------------------+----------+-----------------+
 | IRQ                | Handler                 | Priority | Brings          |
 +--------------------+-------------------------+----------+-----------------+
 | DMA2_Stream3_IRQn  | DMA2_Stream3_IRQHandler | 3        | end of frame    |
 +--------------------+-------------------------+----------+-----------------+
 */

#include <stdbool.h>
#include <string.h>
#include "stm32f4xx_hal.h"
#include "ws2812.h"
#include "system.h"

//Constants
#define WS2812_BYTES_PER_LED 12U //3 colors x 4 SPI bytes
#define WS2812_RESET_BYTES   120U //120 x 8 x 0.32 us = 307 us low
#define WS2812_LED_BYTES     (WS2812_COUNT * WS2812_BYTES_PER_LED) //36 bytes for 3 LEDs
#define WS2812_BUFFER_SIZE   (WS2812_LED_BYTES + WS2812_RESET_BYTES)
#define WS2812_TIMEOUT_MS    2U //a frame takes 0.4 ms

//Two color bits -> one SPI byte
static const uint8_t ws2812_lut[4] = {0x88U, 0x8CU, 0xC8U, 0xCCU};

//Handles and buffer (static: only this file touches them)
static SPI_HandleTypeDef hspi1;
static DMA_HandleTypeDef hdma_spi1_tx; //linked as hspi1.hdmatx
static uint8_t ws2812_work[WS2812_LED_BYTES]; //ws2812_Set writes here
static uint8_t ws2812_dma[WS2812_BUFFER_SIZE]; //the DMA reads here; the reset tail stays 0x00 forever
static volatile bool ws2812_busy = false; //DMA frame in progress

//Functions
static void ws2812_EncodeByte(uint8_t *out, uint8_t value); //1 color byte -> 4 SPI bytes

//Hardware
void ws2812_Init(void)
{
	hspi1.Instance = SPI1; //select
	hspi1.Init.Mode = SPI_MODE_MASTER; //we generate the clock (internally: SCK is not on a pin)
	hspi1.Init.Direction = SPI_DIRECTION_1LINE; //transmit only, data on MOSI
	hspi1.Init.DataSize = SPI_DATASIZE_8BIT; //byte by byte
	hspi1.Init.CLKPolarity = SPI_POLARITY_LOW; //not used by the strip
	hspi1.Init.CLKPhase = SPI_PHASE_1EDGE; //not used by the strip
	hspi1.Init.NSS = SPI_NSS_SOFT; //no chip select pin (SSM = 1, SSI = 1)
	hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_32; //100 MHz / 32 = 3.125 MHz
	hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB; //the strip expects MSB first, and so does the LUT
	hspi1.Init.TIMode = SPI_TIMODE_DISABLE; //Motorola frame
	hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE; //no CRC
	hspi1.Init.CRCPolynomial = 7U; //unused
	if (HAL_SPI_Init(&hspi1) != HAL_OK) //calls HAL_SPI_MspInit() first
	{
		Error_Handler(); //checks error
	}

	(void)memset(ws2812_dma, 0x00, sizeof ws2812_dma); //reset tail = 0x00
	ws2812_SetAll(0U, 0U, 0U); //all LEDs off
	ws2812_Show(); //strip starts dark
}

void HAL_SPI_MspInit(SPI_HandleTypeDef *hspi) //replaces the HAL's weak empty version
{
	GPIO_InitTypeDef gpio = {0}; //pin settings

	if (hspi->Instance != SPI1)
	{
		return;
	}

	/*1. Clocks*/
	__HAL_RCC_GPIOB_CLK_ENABLE(); //PB5
	__HAL_RCC_SPI1_CLK_ENABLE(); //SPI1 is on APB2
	__HAL_RCC_DMA2_CLK_ENABLE(); //DMA2 (AHB1): before HAL_DMA_Init

	/*2. PB5 = SPI1_MOSI (AF5)*/
	gpio.Pin = GPIO_PIN_5; //MOSI
	gpio.Mode = GPIO_MODE_AF_PP; //push-pull: the line must be driven high AND low
	gpio.Pull = GPIO_PULLDOWN; //low while SPI is off: low = idle/reset for the strip
	gpio.Speed = GPIO_SPEED_FREQ_HIGH; //clean edges at 3 MHz
	gpio.Alternate = GPIO_AF5_SPI1; //AF5 on PB5
	HAL_GPIO_Init(GPIOB, &gpio); //Initialization

	/*3. DMA2 Stream3 Channel3: SPI1_TX*/
	hdma_spi1_tx.Instance = DMA2_Stream3; //fixed pair in RM0383
	hdma_spi1_tx.Init.Channel = DMA_CHANNEL_3; //request channel of SPI1_TX
	hdma_spi1_tx.Init.Direction = DMA_MEMORY_TO_PERIPH; //ws2812_dma -> SPI1->DR
	hdma_spi1_tx.Init.PeriphInc = DMA_PINC_DISABLE; //always the same data register
	hdma_spi1_tx.Init.MemInc = DMA_MINC_ENABLE; //next byte each time
	hdma_spi1_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE; //8-bit SPI
	hdma_spi1_tx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
	hdma_spi1_tx.Init.Mode = DMA_NORMAL; //one frame per Show
	hdma_spi1_tx.Init.Priority = DMA_PRIORITY_LOW;
	hdma_spi1_tx.Init.FIFOMode = DMA_FIFOMODE_DISABLE; //direct mode
	if (HAL_DMA_Init(&hdma_spi1_tx) != HAL_OK)
	{
		Error_Handler(); //checks error
	}
	__HAL_LINKDMA(hspi, hdmatx, hdma_spi1_tx); //SPI handle <-> TX DMA handle

	/*4. Interrupt: end of the DMA transfer*/
	HAL_NVIC_SetPriority(DMA2_Stream3_IRQn, 3, 0); //below I2C1 (1) and USART2 (2): the strip can wait
	HAL_NVIC_EnableIRQ(DMA2_Stream3_IRQn);
}

//Actions (only RAM)
void ws2812_Set(uint8_t index, uint8_t red, uint8_t green, uint8_t blue)
{
	if (index >= WS2812_COUNT)
	{
		return; //outside the strip
	}
	uint8_t *led = &ws2812_work[index * WS2812_BYTES_PER_LED]; //this LED's 12 bytes
	ws2812_EncodeByte(&led[0], green); //G first
	ws2812_EncodeByte(&led[4], red); //then R
	ws2812_EncodeByte(&led[8], blue); //then B
}

void ws2812_SetAll(uint8_t red, uint8_t green, uint8_t blue)
{
	for (uint8_t i = 0U; i < WS2812_COUNT; i++)
	{
		ws2812_Set(i, red, green, blue);
	}
}

//Actions (hardware)
void ws2812_Show(void)
{
	uint32_t start = HAL_GetTick(); //for the wait limit

	while (ws2812_busy) //previous frame still leaving (<= 0.4 ms)
	{
		if ((HAL_GetTick() - start) > WS2812_TIMEOUT_MS)
		{
			return; //never wait forever: this frame is skipped, the next one fixes it
		}
	}

	(void)memcpy(ws2812_dma, ws2812_work, WS2812_LED_BYTES); //the DMA gets its own copy, tail stays 0x00
	ws2812_busy = true; //set before the DMA starts
	if (HAL_SPI_Transmit_DMA(&hspi1, ws2812_dma, (uint16_t)sizeof ws2812_dma) != HAL_OK) //returns at once
	{
		ws2812_busy = false; //not started
	}
}

//Interrupt handler and callback
void DMA2_Stream3_IRQHandler(void)
{
	HAL_DMA_IRQHandler(&hdma_spi1_tx); //end of transfer -> HAL_SPI_TxCpltCallback
}

void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
	if (hspi->Instance == SPI1)
	{
		ws2812_busy = false; //ws2812_dma free again
	}
}

//Bits 7-6 -> byte 0, bits 5-4 -> byte 1, bits 3-2 -> byte 2, bits 1-0 -> byte 3
static void ws2812_EncodeByte(uint8_t *out, uint8_t value)
{
	for (uint8_t i = 0U; i < 4U; i++)
	{
		out[i] = ws2812_lut[(value >> (6U - (2U * i))) & 0x03U]; //two bits at a time, MSB first
	}
}
