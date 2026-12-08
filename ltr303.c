#include "ltr303.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <i2c/smbus.h>

static int32_t read_byte(uint8_t reg){
    return i2c_smbus_read_byte_data(LTR303_ADDR, reg);
}
static int32_t write_byte(uint8_t reg, uint8_t value){
    return i2c_smbus_write_byte_data(LTR303_ADDR, reg, value);
}
static uint16_t combine_bytes(uint8_t low, uint8_t high){
    return (uint16_t)((high << 8) | low);
}

int32_t init(int adapter_nr){
    // gör att sensorn börjar mäta
    set_active();
    return 0;
}
int32_t set_active(void){
    // sätt sensorn i aktivt eller inaktivt läge
    write_byte(0x00, 0x01); // sätt sensorn i aktivt läge
    return 0;
}
int32_t set_inactive(void){
    // sätt sensorn i aktivt eller inaktivt läge
    write_byte(0x00, 0x00); // sätt sensorn i inaktivt läge
    return 0;
}
int32_t set_state(int state){
    // sätt sensorn i aktivt eller inaktivt läge
    if(state == 1){
        set_active();
    }
    else{
        set_inactive();
    }
    return 0;
}
int32_t has_new_data(void){
    // returnerar 1 om sensorn har ny data, annars 0
    if(true){
        return 1;
    }
    else{
        return 0;
    }
}
uint16_t sample_data_ch1(void){

}
uint16_t sample_data_ch0(void){

}