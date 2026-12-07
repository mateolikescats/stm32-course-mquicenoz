/*
 * i2c2.h
 * I2C2 bus at 100 kHz on PB10 (SCL) / PB9 (SDA). Shared by the OLED (0x3C)
 * and, from step 5, the DS1307 (0x68). Blocking transfers for now.
 * Author: Mateo Quiceno Zapata
 */

#ifndef I2C2_H
#define I2C2_H

#include <stdbool.h>
#include <stdint.h>

void i2c2_Init(void);
bool i2c2_IsReady(uint8_t addr7); /* true if a device answers ACK at this 7-bit address */
bool i2c2_Write(uint8_t addr7, uint8_t reg, const uint8_t *data, uint16_t size); /* START, addr+W, reg, data..., STOP */
bool i2c2_Read(uint8_t addr7, uint8_t reg, uint8_t *data, uint16_t size); /* START, addr+W, reg, RESTART, addr+R, data..., STOP */
uint32_t i2c2_GetError(void); /* HAL error code of the last failed transfer (0 = none) */

#endif /* I2C2_H */
