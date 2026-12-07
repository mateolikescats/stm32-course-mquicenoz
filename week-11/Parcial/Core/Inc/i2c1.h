/*
 * i2c1.h
 * I2C1 bus at 400 kHz on PB6 (SCL) / PB7 (SDA). Only the ADXL345 (0x53) is
 * on it, so the fast accelerometer does not share time with the OLED.
 * Author: Mateo Quiceno Zapata
 */

#ifndef I2C1_H
#define I2C1_H

#include <stdbool.h>
#include <stdint.h>

void i2c1_Init(void);
bool i2c1_IsReady(uint8_t addr7); /* true if a device answers ACK at this 7-bit address */
bool i2c1_Write(uint8_t addr7, uint8_t reg, const uint8_t *data, uint16_t size); /* START, addr+W, reg, data..., STOP */
bool i2c1_Read(uint8_t addr7, uint8_t reg, uint8_t *data, uint16_t size); /* START, addr+W, reg, RESTART, addr+R, data..., STOP */
bool i2c1_ReadIT(uint8_t addr7, uint8_t reg, uint8_t *data, uint16_t size); /* same as i2c1_Read, by interrupts: returns at once */
bool i2c1_IsIdle(void); /* true when no transfer is running (blocking calls are allowed) */
uint32_t i2c1_GetError(void); /* HAL error code of the last failed transfer (0 = none) */

#endif /* I2C1_H */
