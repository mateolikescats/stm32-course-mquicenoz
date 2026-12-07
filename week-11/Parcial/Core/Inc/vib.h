/*
 * vib.h
 * Vibration analysis of one 512-sample buffer: dominant axis, frequency
 * (zero crossings with hysteresis) and amplitude (half peak-to-peak).
 * Author: Mateo Quiceno Zapata
 */

#ifndef VIB_H
#define VIB_H

#include <stdbool.h>
#include <stdint.h>
#include "accel.h"

#define VIB_FREQ_MIN_X10  100U  /* 10.0 Hz: bottom of the range of interest */
#define VIB_FREQ_MAX_X10  1000U /* 100.0 Hz: top of the range of interest */

typedef struct
{
	bool valid;        /* a vibration was found (amplitude above the noise, >= 2 cycles) */
	uint16_t freq_x10; /* frequency in 0.1 Hz: 234 = 23.4 Hz */
	uint16_t amp_mg;   /* amplitude in mg (half peak-to-peak) */
	uint8_t axis;      /* 0 = X, 1 = Y, 2 = Z: the axis that moves the most */
} vib_result_t;

void vib_Analyze(const acc_block_t *block, uint16_t n, uint16_t fs_hz); /* stores the result */
void vib_Get(vib_result_t *result); /* last result */

#endif /* VIB_H */
