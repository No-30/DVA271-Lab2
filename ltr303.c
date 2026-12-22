#include "ltr303.h"
#include <stdint.h>

static int32_t read_byte(uint8_t reg){
    return 0;
}
static int32_t write_byte(uint8_t reg, uint8_t value){
    return 0;
}
static uint16_t combine_bytes(uint8_t low, uint8_t high){
    return (uint16_t)((high << 8) | low);
}

int32_t init(int adapter_nr);
int32_t set_active(void);
int32_t has_new_data(void);
uint16_t sample_data_ch1(void);
uint16_t sample_data_ch0(void);