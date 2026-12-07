/**
 ******************************************************************************
 * @file           : vib.c
 * @author         : Mateo Quiceno Zapata
 * @brief          : Frequency and amplitude of the vibration, from one full
 *                   ping-pong buffer (512 samples at 800 Hz = 0.64 s).
 ******************************************************************************
 *** DESCRIPTION

 Step 8. Integer math only, no FFT: the signal of one axis is compared with
 its own mean, and the rising crossings are counted.

 1. Per axis: min, max, mean. Gravity is a constant, so it only moves the
    mean, never the peak-to-peak (ptp). The axis with the largest ptp wins.

 2. Amplitude = ptp / 2, in mg (x 3.9). Below VIB_NOISE_COUNTS -> no vibration.

 3. Frequency: rising crossings of the mean, with hysteresis h = ptp / 4 so
    the noise near the mean does not count as extra crossings:

      mean+h ......../‾‾\........../‾‾\......
      mean   ------/----\--------/----\-----
      mean-h ..\__/......\__/..........\__/..
                   ^ first          ^ last       rising crossings

    cycles between first and last = crossings - 1
    f = cycles x fs / (last - first)    (in samples: fractions of a cycle
                                          at both ends do not count)
    x10 for one decimal: 0.1 Hz resolution.

 ***LIMITS

   fs = 800 Hz -> Nyquist 400 Hz: 100 Hz is sampled 8 times per cycle.
   0.64 s window -> at 10 Hz only ~6 cycles: still >= 2 crossings.
   With "acc freq 100" the Nyquist limit is 50 Hz: results above it are wrong.
 */

#include "vib.h"
#include "adxl345.h"

//Constants
#define VIB_NOISE_COUNTS 16 //peak-to-peak below 16 counts (62 mg) = no vibration
#define VIB_MIN_CROSSINGS 2U //two rising crossings = one whole cycle

//Last result
static vib_result_t vib_last = {false, 0U, 0U, 0U};

//Functions
static int16_t vib_Axis(const acc_sample_t *s, uint8_t axis); //X, Y or Z of one sample

void vib_Analyze(const acc_sample_t *buf, uint16_t n, uint16_t fs_hz)
{
	int16_t min[3] = {INT16_MAX, INT16_MAX, INT16_MAX};
	int16_t max[3] = {INT16_MIN, INT16_MIN, INT16_MIN};
	int32_t sum[3] = {0, 0, 0}; //512 x 32767 < 2^31: fits
	uint8_t axis = 0U; //winner
	int32_t ptp; //peak-to-peak of the winner
	int32_t mean; //mean of the winner
	int32_t h; //hysteresis
	bool below = false; //signal went under mean - h
	uint16_t crossings = 0U;
	uint16_t first = 0U, last = 0U; //sample index of the first and last rising crossing
	vib_result_t r = {false, 0U, 0U, 0U};

	if ((n == 0U) || (fs_hz == 0U))
	{
		return;
	}

	/*1. min, max, sum per axis*/
	for (uint16_t i = 0U; i < n; i++)
	{
		for (uint8_t a = 0U; a < 3U; a++)
		{
			int16_t v = vib_Axis(&buf[i], a);
			min[a] = (v < min[a]) ? v : min[a];
			max[a] = (v > max[a]) ? v : max[a];
			sum[a] += v;
		}
	}
	for (uint8_t a = 1U; a < 3U; a++)
	{
		if ((max[a] - min[a]) > (max[axis] - min[axis]))
		{
			axis = a; //moves more than the previous winner
		}
	}
	ptp = (int32_t)max[axis] - min[axis];
	mean = sum[axis] / (int32_t)n;

	/*2. Amplitude*/
	r.axis = axis;
	r.amp_mg = (uint16_t)(((ptp / 2) * ADXL_MG_PER_COUNT_X10) / 10);
	if (ptp < VIB_NOISE_COUNTS)
	{
		vib_last = r; //only noise: amplitude shown, no frequency
		return;
	}

	/*3. Rising crossings with hysteresis*/
	h = ptp / 4;
	for (uint16_t i = 0U; i < n; i++)
	{
		int32_t v = vib_Axis(&buf[i], axis);
		if (v < (mean - h))
		{
			below = true; //armed
		}
		else if (below && (v > (mean + h)))
		{
			below = false; //one rising crossing
			if (crossings == 0U)
			{
				first = i;
			}
			last = i;
			crossings++;
		}
	}

	if ((crossings >= VIB_MIN_CROSSINGS) && (last > first))
	{
		r.valid = true;
		r.freq_x10 = (uint16_t)(((uint32_t)(crossings - 1U) * fs_hz * 10U) / (uint32_t)(last - first));
	}
	vib_last = r;
}

void vib_Get(vib_result_t *result)
{
	*result = vib_last;
}

static int16_t vib_Axis(const acc_sample_t *s, uint8_t axis)
{
	if (axis == 0U)
	{
		return s->x;
	}
	if (axis == 1U)
	{
		return s->y;
	}
	return s->z;
}
