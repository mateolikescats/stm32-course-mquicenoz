/**
 ******************************************************************************
 * @file           : accel.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : ADXL345 sampler: DATA_READY interrupt -> I2C1 interrupt
 *                   read -> 512-sample ping-pong buffers.
 ******************************************************************************
 *** DESCRIPTION

 Step 7. The SENSOR decides when to sample, not a timer and not the main
 loop. Each sample is a chain of interrupts, the CPU never waits:

   ADXL345 new sample (800 Hz)
      |  INT1 goes high (DATA_READY)
      v
   PA0 rising edge -> EXTI0_IRQHandler -> HAL_GPIO_EXTI_Callback
      |  i2c1_ReadIT(0x53, 0x32, 6 bytes)        returns at once
      v
   I2C1_EV_IRQHandler x ~10 (START, address, register, RESTART, 6 bytes)
      |  reading X0..Z1 clears DATA_READY: INT1 goes low again
      v
   HAL_I2C_MemRxCpltCallback -> acc_x/y/z[fill][pos]

 The main loop is free all that time: the OLED (93 ms blocking) does not
 lose samples, because 93 ms = 75 samples << 512.

 ***ARRAYS: one per axis, int16_t

   acc_x[2][512]   acc_y[2][512]   acc_z[2][512]      ([buffer A/B][sample])

   int16_t because the ADXL345 gives each axis as a signed 16-bit value
   (two's complement, X0 = low byte, X1 = high byte). Signed: the
   acceleration can point both ways. 3 axes x 2 buffers x 512 x 2 B = 6 KB.

 ***PING-PONG (same rule as the USART2 reception)

   ready[i] = false -> buffer i belongs to the sampler (it is being filled)
   ready[i] = true  -> buffer i belongs to the main loop (analysis, dump)

     sampler  : fills A ----> fills B ----> fills A ---->
     main loop:        uses A        uses B        uses A

 When a buffer is full and the other one is still in use (a long "acc dump"),
 the sampler keeps reading the sensor (INT1 must be cleared) but drops the
 samples and counts them in 'lost'. Data may be lost, never mixed.

 ***INTERRUPTS

 +-------------+-----------------------+----------+--------------------------+
 | IRQ         | Handler               | Priority | Brings                   |
 +-------------+-----------------------+----------+--------------------------+
 | EXTI0_IRQn  | EXTI0_IRQHandler      | 1        | DATA_READY (PA0 rising)  |
 | I2C1_EV_IRQn| I2C1_EV_IRQHandler    | 1        | each step of the read    |
 | I2C1_ER_IRQn| I2C1_ER_IRQHandler    | 1        | I2C1 errors              |
 +-------------+-----------------------+----------+--------------------------+
 Same priority: none of them interrupts another, so the flags below are only
 shared with the main loop, which protects them with __disable_irq().

 ***STUCK EDGE

 If a new sample arrives while the previous one is still being read, INT1
 never goes low and there is no new rising edge. Two guards:
   1. after each read, if PA0 is still high, read again at once.
   2. accel_Poll(): no sample for 10 ms and PA0 high -> read again.
 */

#include <string.h>
#include "stm32f4xx_hal.h"
#include "accel.h"
#include "adxl345.h"
#include "i2c1.h"

//Constants
#define ACC_INT_PORT     GPIOA //ADXL345 INT1 -> PA0
#define ACC_INT_PIN      GPIO_PIN_0
#define ACC_STUCK_MS     10U //no sample this long = stuck (one sample every 1.25 ms)
#define ACC_STOP_WAIT_MS 5U //a 6-byte read takes ~0.25 ms
#define ACC_RATE_WINDOW  1000U //measure the real rate over 1 s

//Buffers (6 KB in RAM: 3 axes x 2 buffers x 512 x 2 bytes). [0] = A, [1] = B
static int16_t acc_x[2][ACC_BUF_LEN]; //X axis, raw counts
static int16_t acc_y[2][ACC_BUF_LEN]; //Y axis
static int16_t acc_z[2][ACC_BUF_LEN]; //Z axis
static volatile bool acc_ready[2] = {false, false}; //who owns each buffer (see above)
static volatile uint8_t acc_fill = 0U; //buffer the sampler is filling
static volatile uint16_t acc_pos = 0U; //next position in it
static volatile bool acc_paused = false; //both buffers full: samples dropped
static uint8_t acc_read_index = 0U; //next buffer the main loop uses (main loop only)

//Sampler state
static uint8_t acc_rx[6]; //X0 X1 Y0 Y1 Z0 Z1, written by the I2C1 interrupts
static volatile bool acc_running = false; //EXTI0 accepted
static volatile bool acc_reading = false; //an I2C1 interrupt read is in progress
static volatile acc_sample_t acc_latest = {0, 0, 0}; //newest sample
static volatile uint32_t acc_count = 0U; //samples read
static volatile uint32_t acc_lost = 0U; //samples dropped (paused)
static volatile uint32_t acc_errors = 0U; //I2C1 errors
static volatile uint32_t acc_last_ms = 0U; //tick of the last sample
static uint32_t acc_rate_hz = 0U; //measured rate (main loop only)

//Functions
static void accel_StartRead(void); //starts one 6-byte interrupt read, if none is running
static bool accel_IntHigh(void); //PA0 level: DATA_READY still set?

//Hardware
bool accel_Init(void)
{
	GPIO_InitTypeDef gpio = {0}; //pin settings

	/*1. PA0 = EXTI0, rising edge*/
	__HAL_RCC_GPIOA_CLK_ENABLE(); //PA0
	__HAL_RCC_SYSCFG_CLK_ENABLE(); //SYSCFG_EXTICR1 chooses port A for EXTI0
	gpio.Pin = ACC_INT_PIN;
	gpio.Mode = GPIO_MODE_IT_RISING; //EXTI0 on the rising edge of INT1
	gpio.Pull = GPIO_PULLDOWN; //INT1 is push-pull; pull-down only keeps PA0 low if unplugged
	HAL_GPIO_Init(ACC_INT_PORT, &gpio); //also writes EXTICR1, IMR and RTSR
	HAL_NVIC_SetPriority(EXTI0_IRQn, 1, 0); //same level as I2C1

	/*2. ADXL345: 800 Hz, DATA_READY -> INT1*/
	if (!adxl_SetRate(ACC_RATE_HZ) || !adxl_SetDataReady(true))
	{
		return false;
	}

	/*3. Go*/
	accel_Start();
	return true;
}

void accel_Start(void)
{
	__disable_irq(); //the partial buffer starts again: no gap inside a buffer
	if (!acc_paused)
	{
		acc_pos = 0U;
	}
	acc_running = true;
	__enable_irq();

	acc_last_ms = HAL_GetTick(); //the stuck guard starts counting now
	__HAL_GPIO_EXTI_CLEAR_IT(ACC_INT_PIN); //forget an old edge (EXTI_PR)
	HAL_NVIC_ClearPendingIRQ(EXTI0_IRQn); //and in the NVIC
	HAL_NVIC_EnableIRQ(EXTI0_IRQn);
	accel_StartRead(); //if INT1 is already high there will be no edge: read now, that clears it
}

void accel_Stop(void)
{
	uint32_t start = HAL_GetTick(); //for the wait limit

	acc_running = false; //callbacks stop starting new reads
	HAL_NVIC_DisableIRQ(EXTI0_IRQn); //no more DATA_READY edges
	while (acc_reading || !i2c1_IsIdle()) //let the read in progress finish
	{
		if ((HAL_GetTick() - start) > ACC_STOP_WAIT_MS)
		{
			acc_reading = false; //never wait forever
			return;
		}
	}
}

bool accel_IsRunning(void)
{
	return acc_running;
}

void accel_Poll(void)
{
	static uint32_t window_start = 0U; //start of the 1 s window
	static uint32_t window_count = 0U; //acc_count at that moment
	uint32_t now = HAL_GetTick();

	/*1. Real rate: samples counted in the last second*/
	if ((now - window_start) >= ACC_RATE_WINDOW)
	{
		acc_rate_hz = acc_count - window_count; //unsigned subtraction: right after wrap-around too
		window_count = acc_count;
		window_start = now;
	}

	/*2. Stuck guard*/
	if (acc_running && !acc_reading && ((now - acc_last_ms) > ACC_STUCK_MS) && accel_IntHigh())
	{
		acc_last_ms = now; //try once per 10 ms, not on every loop
		accel_StartRead();
	}
}

//Buffers (main loop side)
bool accel_GetFull(acc_block_t *block)
{
	if (!acc_ready[acc_read_index])
	{
		return false; //still being filled
	}
	block->x = acc_x[acc_read_index]; //the three arrays of the same buffer
	block->y = acc_y[acc_read_index];
	block->z = acc_z[acc_read_index];
	return true;
}

void accel_Release(void)
{
	if (!acc_ready[acc_read_index])
	{
		return; //nothing was taken
	}

	__disable_irq(); //give the buffer back and read acc_paused together
	acc_ready[acc_read_index] = false; //back to the sampler
	if (acc_paused)
	{
		acc_paused = false; //the sampler continues in the buffer just freed
		acc_fill = acc_read_index;
		acc_pos = 0U;
	}
	__enable_irq();

	acc_read_index = (uint8_t)(1U - acc_read_index); //A, B, A, ...
}

//Values
void accel_GetLatest(acc_sample_t *sample)
{
	__disable_irq(); //the three axes of the same sample
	sample->x = acc_latest.x;
	sample->y = acc_latest.y;
	sample->z = acc_latest.z;
	__enable_irq();
}

uint32_t accel_GetCount(void)
{
	return acc_count;
}

uint32_t accel_GetLost(void)
{
	return acc_lost;
}

uint32_t accel_GetErrors(void)
{
	return acc_errors;
}

uint32_t accel_GetMeasuredHz(void)
{
	return acc_rate_hz;
}

//Actions
static void accel_StartRead(void)
{
	bool go; //this call owns the read

	__disable_irq(); //called from EXTI0 and from the main loop: test and set together
	go = !acc_reading;
	if (go)
	{
		acc_reading = true;
	}
	__enable_irq();

	if (go && !i2c1_ReadIT(ADXL_ADDR, ADXL_REG_DATAX0, acc_rx, sizeof acc_rx))
	{
		acc_reading = false; //bus busy (a blocking command?): the stuck guard retries
	}
}

static bool accel_IntHigh(void)
{
	return HAL_GPIO_ReadPin(ACC_INT_PORT, ACC_INT_PIN) == GPIO_PIN_SET;
}

//Interrupt handlers and callbacks: store + flag, no decisions
void EXTI0_IRQHandler(void)
{
	HAL_GPIO_EXTI_IRQHandler(ACC_INT_PIN); //clears the pending bit, calls the callback
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
	if ((GPIO_Pin == ACC_INT_PIN) && acc_running)
	{
		accel_StartRead(); //DATA_READY: go and get the sample
	}
}

void HAL_I2C_MemRxCpltCallback(I2C_HandleTypeDef *hi2c)
{
	acc_sample_t s; //decoded sample

	if (hi2c->Instance != I2C1)
	{
		return; //only the sampler uses interrupt reads
	}

	s.x = (int16_t)(((uint16_t)acc_rx[1] << 8) | acc_rx[0]); //LSB first
	s.y = (int16_t)(((uint16_t)acc_rx[3] << 8) | acc_rx[2]);
	s.z = (int16_t)(((uint16_t)acc_rx[5] << 8) | acc_rx[4]);
	acc_latest.x = s.x;
	acc_latest.y = s.y;
	acc_latest.z = s.z;
	acc_count++;
	acc_last_ms = HAL_GetTick();

	if (acc_paused)
	{
		acc_lost++; //both buffers in use: drop it
	}
	else
	{
		acc_x[acc_fill][acc_pos] = s.x; //one value in each axis array
		acc_y[acc_fill][acc_pos] = s.y;
		acc_z[acc_fill][acc_pos] = s.z;
		acc_pos++;
		if (acc_pos >= ACC_BUF_LEN) //buffer full
		{
			uint8_t next = (uint8_t)(1U - acc_fill);
			acc_ready[acc_fill] = true; //to the main loop
			acc_pos = 0U;
			if (!acc_ready[next])
			{
				acc_fill = next; //continue in the other one
			}
			else
			{
				acc_paused = true; //other one still in use
			}
		}
	}

	acc_reading = false;
	if (acc_running && accel_IntHigh())
	{
		accel_StartRead(); //a new sample arrived during the read: no edge will come, read now
	}
}

void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c)
{
	if (hi2c->Instance == I2C1)
	{
		acc_errors++;
		acc_reading = false; //the stuck guard starts a new read
	}
}
