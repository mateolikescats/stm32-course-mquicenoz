/**
 ******************************************************************************
 * @file           : stm32f4xx_it.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : System interrupt handlers.
 ******************************************************************************
 *** DESCRIPTION

 Only the core handlers live here. A peripheral handler lives in the module
 that owns the peripheral, because each handler name can be defined only once
 in the whole program. Each new module adds its row to this table:

   +----------------------------+----------------------------------+
   | Handler                    | File                             |
   +----------------------------+----------------------------------+
   | SysTick_Handler            | here                             |
   | TIM1_BRK_TIM9_IRQHandler   | blinky.c                         |
   | USART2_IRQHandler          | uart2.c                          |
   | DMA1_Stream5_IRQHandler    | uart2.c (USART2 RX)              |
   | DMA1_Stream6_IRQHandler    | uart2.c (USART2 TX)              |
   | EXTI0_IRQHandler           | accel.c (ADXL345 DATA_READY)     |
   | I2C1_EV_IRQHandler         | i2c1.c (sampler reads)           |
   | I2C1_ER_IRQHandler         | i2c1.c                           |
   | DMA2_Stream3_IRQHandler    | ws2812.c (SPI1 TX)               |
   +----------------------------+----------------------------------+
 */

#include "stm32f4xx_hal.h"

//Interrupt handlers
void SysTick_Handler(void)
{
	HAL_IncTick(); //+1 ms: HAL_GetTick(), HAL_Delay() and every HAL timeout use it
}
