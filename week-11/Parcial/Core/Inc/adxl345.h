/*
 * adxl345.h
 * ADXL345 accelerometer on I2C1: chip ID, range, output data rate,
 * DATA_READY on INT1 (PA0), raw X/Y/Z (full resolution, 3.9 mg per count).
 * Author: Mateo Quiceno Zapata
 */

#ifndef ADXL345_H
#define ADXL345_H

#include <stdbool.h>
#include <stdint.h>

#define ADXL_ADDR    0x53U /* SDO -> GND. With SDO -> 3V3 it is 0x1D */
#define ADXL_DEVID   0xE5U /* fixed value of register 0x00 */

#define ADXL_MG_PER_COUNT_X10 39 /* full resolution: 3.9 mg per count in every range */
#define ADXL_REG_DATAX0       0x32U /* first of the 6 data registers X0 X1 Y0 Y1 Z0 Z1 */

bool adxl_Init(void); /* false if the chip does not answer or the ID is wrong */
uint8_t adxl_GetId(void); /* last ID read (0xE5 if it is a real ADXL345) */
bool adxl_ReadId(uint8_t *id); /* reads register 0x00 again, now */
bool adxl_ReadXYZ(int16_t *x, int16_t *y, int16_t *z); /* raw counts, ~256 = 1 g */
bool adxl_SetRange(uint8_t g); /* 2, 4, 8 or 16 g; false for any other value */
uint8_t adxl_GetRange(void); /* current range in g */
bool adxl_SetRate(uint16_t hz); /* output data rate: 100, 200, 400, 800, 1600 or 3200 Hz */
uint16_t adxl_GetRate(void); /* current output data rate in Hz */
bool adxl_SetDataReady(bool enable); /* DATA_READY interrupt on INT1 on/off */

#endif /* ADXL345_H */
