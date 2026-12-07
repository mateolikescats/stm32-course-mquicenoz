/*
 * accel.h
 * ADXL345 sampler: DATA_READY (INT1 -> PA0 -> EXTI0) starts an I2C1 read by
 * interrupts, and each sample goes into one of two 512-sample buffers
 * (ping-pong). The main loop takes a full buffer, uses it and gives it back.
 * Author: Mateo Quiceno Zapata
 */

#ifndef ACCEL_H
#define ACCEL_H

#include <stdbool.h>
#include <stdint.h>

#define ACC_BUF_LEN  512U /* samples per buffer: 0.64 s at 800 Hz */
#define ACC_RATE_HZ  800U /* output data rate at start-up: Nyquist 400 Hz >> 100 Hz */

typedef struct
{
	int16_t x; /* raw counts, 3.9 mg each */
	int16_t y;
	int16_t z;
} acc_sample_t;

bool accel_Init(void); /* PA0 EXTI0, 800 Hz, DATA_READY on INT1, starts sampling */
void accel_Start(void); /* sampling on (EXTI0 enabled, first read) */
void accel_Stop(void); /* sampling off, waits for the read in progress: I2C1 free for blocking calls */
bool accel_IsRunning(void);
void accel_Poll(void); /* main loop: measures the real rate, restarts a stuck sampler */

const acc_sample_t *accel_GetFull(void); /* next full buffer, or NULL if none yet */
void accel_Release(void); /* the buffer from accel_GetFull goes back to the sampler */

void accel_GetLatest(acc_sample_t *sample); /* newest sample, buffers or not */
uint32_t accel_GetCount(void); /* samples read since start-up */
uint32_t accel_GetLost(void); /* samples dropped because both buffers were full */
uint32_t accel_GetErrors(void); /* I2C1 errors during interrupt reads */
uint32_t accel_GetMeasuredHz(void); /* samples counted in the last second */

#endif /* ACCEL_H */
