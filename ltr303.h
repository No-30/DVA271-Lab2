#ifndef LTR303_H
#define LTR303_H
#define LTR303_ADDR 0x29

#include "ltr303.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <i2c/smbus.h>

int32_t init(int adapter_nr);
int32_t set_active(void);
int32_t set_inactive(void);
int32_t set_state(int state);
int32_t has_new_data(void);
uint16_t sample_data_ch1(void);
uint16_t sample_data_ch0(void);

#endif //↑ ↑ ↓ ↓ ← → ← → B A (Start)