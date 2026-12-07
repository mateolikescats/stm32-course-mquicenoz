/**
 ******************************************************************************
 * @file           : mco.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : MCO1 on PA8: an internal clock on a pin, source and
 *                   prescaler selectable at run time.
 ******************************************************************************
 *** DESCRIPTION

 Step 6. RCC_CFGR has a small multiplexer and a divider in front of PA8:

          MCO1[1:0] (bits 22:21)      MCO1PRE[2:0] (bits 26:24)
   HSI ----|00\
   LSE ----|01 |--------------------> [ / 1..5 ] ----> PA8 (AF0)
   HSE ----|10 |   (HSE: not used,
   PLL ----|11/     no crystal fitted)

   +--------+------------+-----------+-----------+------------------------+
   | Source | Frequency  | / 1       | / 5       | Note                   |
   +--------+------------+-----------+-----------+------------------------+
   | hsi    | 16 MHz     | 16 MHz    | 3.2 MHz   | at reset               |
   | lse    | 32.768 kHz | 32768 Hz  | 6553.6 Hz | crystal X2 of Nucleo   |
   | pll    | 100 MHz    | 100 MHz   | 20 MHz    | /1 is too fast for the |
   |        |            |           |           | pin: use /4 or /5      |
   +--------+------------+-----------+-----------+------------------------+

   MCO1PRE codes: 0xx = /1, 100 = /2, 101 = /3, 110 = /4, 111 = /5.

 ***LSE

 The LSE lives in the backup domain (RCC_BDCR). After reset that domain is
 write protected, so before LSEON:
   1. PWREN = 1 (RCC_APB1ENR): clock of the PWR block
   2. DBP   = 1 (PWR_CR): disable backup domain write protection
   3. LSEON = 1 (RCC_BDCR): start the crystal
 The crystal needs a few hundred ms to start (LSERDY). mco_Init() does not
 wait for it: the boot stays fast, and "mco src lse" checks LSERDY.

 HAL_RCC_MCOConfig() writes MCO1 and MCO1PRE and sets PA8 as AF0, push-pull,
 very high speed (the pin must follow 20 MHz edges).
 */

#include "stm32f4xx_hal.h"
#include "mco.h"

//State
static mco_src_t mco_src = MCO_HSI; //current source
static uint8_t mco_pre = 1U; //current prescaler, 1..5

//index = prescaler (1..5) -> HAL code for MCO1PRE. Index 0 unused
static const uint32_t mco_pre_code[MCO_PRE_MAX + 1U] =
{
	RCC_MCODIV_1, RCC_MCODIV_1, RCC_MCODIV_2, RCC_MCODIV_3, RCC_MCODIV_4, RCC_MCODIV_5
};

//Functions
static void mco_Apply(void); //writes source + prescaler to RCC_CFGR and sets PA8

void mco_Init(void)
{
	/*1. LSE: unlock the backup domain and start the crystal (no wait)*/
	__HAL_RCC_PWR_CLK_ENABLE(); //PWREN: PWR_CR can be written
	HAL_PWR_EnableBkUpAccess(); //DBP = 1: RCC_BDCR can be written
	__HAL_RCC_LSE_CONFIG(RCC_LSE_ON); //LSEON = 1, LSERDY comes later

	/*2. MCO1: HSI / 1 on PA8*/
	mco_Apply();
}

bool mco_SetSource(mco_src_t src)
{
	if (src > MCO_PLL)
	{
		return false; //not one of the three sources
	}
	if ((src == MCO_LSE) && !mco_LseReady())
	{
		return false; //an LSE that is not running gives a flat line on PA8
	}
	mco_src = src;
	mco_Apply();
	return true;
}

bool mco_SetPrescaler(uint8_t pre)
{
	if ((pre < MCO_PRE_MIN) || (pre > MCO_PRE_MAX))
	{
		return false;
	}
	mco_pre = pre;
	mco_Apply();
	return true;
}

mco_src_t mco_GetSource(void)
{
	return mco_src;
}

uint8_t mco_GetPrescaler(void)
{
	return mco_pre;
}

uint32_t mco_GetFreq(void)
{
	uint32_t source_hz = HSI_VALUE; //16 MHz

	if (mco_src == MCO_LSE)
	{
		source_hz = LSE_VALUE; //32768 Hz
	}
	else if (mco_src == MCO_PLL)
	{
		source_hz = HAL_RCC_GetSysClockFreq(); //SYSCLK comes from the PLL: 100 MHz
	}
	return source_hz / mco_pre;
}

const char *mco_SourceName(mco_src_t src)
{
	const char *name = "hsi";

	if (src == MCO_LSE)
	{
		name = "lse";
	}
	else if (src == MCO_PLL)
	{
		name = "pll";
	}
	return name;
}

bool mco_LseReady(void)
{
	return __HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY) != 0U; //RCC_BDCR.LSERDY
}

static void mco_Apply(void)
{
	uint32_t hal_src = RCC_MCO1SOURCE_HSI; //MCO1 = 00

	if (mco_src == MCO_LSE)
	{
		hal_src = RCC_MCO1SOURCE_LSE; //MCO1 = 01
	}
	else if (mco_src == MCO_PLL)
	{
		hal_src = RCC_MCO1SOURCE_PLLCLK; //MCO1 = 11
	}
	HAL_RCC_MCOConfig(RCC_MCO1, hal_src, mco_pre_code[mco_pre]); //RCC_CFGR + PA8 AF0
}
