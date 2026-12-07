/**
 ******************************************************************************
 * @file           : system.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : Clock tree setup (HSI + PLL = 100 MHz) and the common
 *                   error trap.
 ******************************************************************************
 *** DESCRIPTION

 Step 2: the clock goes from HSI 16 MHz (Tarea 3) to 100 MHz, the maximum of
 the STM32F411. The PLL multiplies the HSI:

   HSI 16 MHz --/M--> 2 MHz --xN--> 200 MHz (VCO) --/P--> 100 MHz = SYSCLK
               M = 8          N = 100                P = 2
                                                --/Q--> 50 MHz (USB, unused)

   +----------------+--------+----------------------------+-------------------+
   | Stage          | Value  | Allowed range (RM0383)     | Why this value    |
   +----------------+--------+----------------------------+-------------------+
   | VCO input      | 2 MHz  | 1..2 MHz                   | 2 MHz: less jitter|
   | VCO output     | 200 MHz| 100..432 MHz               | 2 MHz x 100       |
   | SYSCLK = HCLK  | 100 MHz| <= 100 MHz                 | 200 / 2           |
   | PCLK1 (APB1)   | 50 MHz | <= 50 MHz                  | HCLK / 2          |
   | PCLK2 (APB2)   | 100 MHz| <= 100 MHz                 | HCLK / 1          |
   +----------------+--------+----------------------------+-------------------+

   Timer clocks: if an APB divider is not 1, the timers on that bus count at
   twice PCLK. So TIM2..TIM5 (APB1) count at 2 x 50 = 100 MHz, and TIM9
   (APB2, divider 1) counts at PCLK2 = 100 MHz.

 Two things must be ready BEFORE the CPU runs at 100 MHz:

 - Voltage scale 1 (PWR_CR.VOS): the regulator gives the higher core voltage
   that 100 MHz needs. The PWR clock must be on to write it.
 - Flash wait states: the flash is slower than the CPU. RM0383 Table 5, at
   2.7..3.6 V: 90 < HCLK <= 100 MHz needs 3 wait states (LATENCY = 3).
   HAL_RCC_ClockConfig() raises the latency before switching SYSCLK.

 Peripherals that compute their timing from the bus clocks (USART baud rate,
 timer prescalers, I2C speed) read the new values from the HAL, so the
 blinky keeps 250 ms without any change in blinky.c.
 */

#include "stm32f4xx_hal.h"
#include "system.h"

//Constants: PLL factors (see the table above)
#define PLL_M 8U   //16 MHz / 8 = 2 MHz VCO input
#define PLL_N 100U //2 MHz x 100 = 200 MHz VCO output
#define PLL_Q 4U   //200 / 4 = 50 MHz, only for USB/SDIO (not used)

//Hardware
void SystemClock_Config(void)
{
	RCC_OscInitTypeDef osc = {0}; //oscillator + PLL settings
	RCC_ClkInitTypeDef clk = {0}; //bus clock settings

	/*1. Regulator: voltage scale 1, needed above 84 MHz*/
	__HAL_RCC_PWR_CLK_ENABLE(); //PWR is on APB1: its clock must be on to write PWR_CR
	__HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1); //VOS = scale 1

	/*2. Oscillator: HSI on, PLL from HSI*/
	osc.OscillatorType      = RCC_OSCILLATORTYPE_HSI; //configure the HSI
	osc.HSIState            = RCC_HSI_ON; //16 MHz internal RC
	osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT; //factory trimming
	osc.PLL.PLLState        = RCC_PLL_ON; //start the PLL
	osc.PLL.PLLSource       = RCC_PLLSOURCE_HSI; //PLL input = HSI 16 MHz
	osc.PLL.PLLM            = PLL_M; //VCO input 2 MHz
	osc.PLL.PLLN            = PLL_N; //VCO output 200 MHz
	osc.PLL.PLLP            = RCC_PLLP_DIV2; //SYSCLK = 100 MHz
	osc.PLL.PLLQ            = PLL_Q; //48 MHz domain, unused
	if (HAL_RCC_OscConfig(&osc) != HAL_OK) //waits for PLLRDY (with timeout)
	{
		Error_Handler(); //PLL did not lock
	}

	/*3. Buses: PLL as SYSCLK, APB1 /2, APB2 /1, 3 flash wait states*/
	clk.ClockType      = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
	                     RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2; //the four clocks
	clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK; //SYSCLK = 100 MHz
	clk.AHBCLKDivider  = RCC_SYSCLK_DIV1; //HCLK  = 100 MHz (CPU, DMA, GPIO)
	clk.APB1CLKDivider = RCC_HCLK_DIV2; //PCLK1 = 50 MHz (USART2, I2C1/2, TIM2..5), max 50
	clk.APB2CLKDivider = RCC_HCLK_DIV1; //PCLK2 = 100 MHz (TIM9, SPI1)
	if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_3) != HAL_OK) //3 WS: RM0383 Table 5
	{
		Error_Handler(); //checks error
	}
	//HAL_RCC_ClockConfig also updates SystemCoreClock and restarts SysTick at 1 ms
}

//Error trap: every failed HAL call ends here
void Error_Handler(void)
{
	__disable_irq(); //no more interrupts -> the blinky freezes: "CPU stuck"
	while (1)
	{
		//stay here: the debugger call stack shows which call failed
	}
}
