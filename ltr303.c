#define _POSIX_C_SOURCE 200809L

#include "ltr303.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <i2c/smbus.h>

// Fildeskriptorn delas av alla funktioner; -1 betyder att init() inte lyckats.
static int i2c_fd = -1;

// Läser en byte från reg, alltså registeradressen. Kräver att init() har
// öppnat adaptern. Returnerar 0..255 eller -errno om läsningen misslyckas.
static int32_t read_byte(uint8_t reg)
{
    if (i2c_fd < 0) {
        errno = EBADF;
        return -errno;
    }

    int32_t value = i2c_smbus_read_byte_data(i2c_fd, reg);
    if (value < 0 && errno == 0) {
        errno = EIO;
    }
    // SMBus lämnar själva byten som returvärde, inte via en pekare.
    return value < 0 ? -errno : value;
}

// Skriver value till registret reg. Kräver att init() har öppnat adaptern.
// Returvärdet är 0 vid framgång eller -errno om SMBus-skrivningen misslyckas.
static int32_t write_byte(uint8_t reg, uint8_t value)
{
    if (i2c_fd < 0) {
        errno = EBADF;
        return -errno;
    }

    // result är 0 vid lyckad SMBus-skrivning och negativt vid fel.
    int32_t result = i2c_smbus_write_byte_data(i2c_fd, reg, value);
    if (result < 0) {
        if (errno == 0) {
            errno = EIO;
        }
        return -errno;
    }
    return 0;
}

// Ändrar en bitgrupp i ett register utan att skriva över de andra
// inställningarna som ligger i samma register.
static int32_t update_bits(uint8_t reg, uint8_t mask, uint8_t shift,
                           uint8_t setting)
{
    int32_t current = read_byte(reg);
    if (current < 0) {
        return current;
    }

    uint8_t preserved_bits = (uint8_t)current & (uint8_t)~mask; // Bevara de bitar som inte ska ändras. genom att AND:a med NOT-masken, sätts de bitar som ska ändras till 0 och de som ska bevaras till 1.
    uint8_t setting_bits = (uint8_t)((setting << shift) & mask); // Flytta upp de nya bitarna till rätt position och maskera bort eventuella oönskade bitar. Genom att skifta vänster med shift, placeras de nya bitarna på rätt plats, och AND:a med masken säkerställer att endast de relevanta bitarna påverkas.
    return write_byte(reg, (uint8_t)(preserved_bits | setting_bits));
}

// LTR-303 skickar låg byte först; flytta upp high och lägg till low.
static uint16_t combine_bytes(uint8_t low, uint8_t high)
{
    return (uint16_t)(((uint16_t)high << 8) | low);//bitshifta vänster 8 steg och OR:a med low
}

// low_reg och high_reg är kanalens register för låg respektive hög byte.
// Läs båda och kombinera dem. UINT16_MAX tillsammans med errno != 0
// betyder att en läsning misslyckades.
static uint16_t sample_channel(uint8_t low_reg, uint8_t high_reg)
static uint16_t sample_channel(uint8_t low_reg, uint8_t high_reg)
{
    errno = 0;
    // low och high innehåller registervärdena, eller negativ felkod.
    int32_t low = read_byte(low_reg);
    if (low < 0) {
        return UINT16_MAX;
    }

    // high är kanalens mest signifikanta byte.
    int32_t high = read_byte(high_reg);
    if (high < 0) {
        return UINT16_MAX;
    }

    return combine_bytes((uint8_t)low, (uint8_t)high);
}

// Samma grundinställningar används både vid start och efter reset.
static int32_t configure_defaults(void)
{
    if (set_inactive() < 0 ||
        set_integration_time(0) < 0 ||
        set_measurement_rate(3) < 0 ||
        set_gain(0) < 0 ||
        set_active() < 0) {
        return -errno;
    }

    return 0;
}

int32_t init(int adapter_nr)
{
    // adapter_nr blir suffixet i enhetsnamnet, till exempel 1 -> i2c-1.
    if (adapter_nr < 0) {
        errno = EINVAL;
        return -errno;
    }

    // device_path blir /dev/i2c-N; path_length kontrollerar att den ryms.
    char device_path[32];
    int path_length = snprintf(device_path, sizeof(device_path),
                               "/dev/i2c-%d", adapter_nr);
    if (path_length < 0 || (size_t)path_length >= sizeof(device_path)) {
        errno = EINVAL;
        return -errno;
    }

    // En ny initiering ersätter eventuell tidigare adapteranslutning.
    if (i2c_fd >= 0) {
        close(i2c_fd);
        i2c_fd = -1;
    }

    i2c_fd = open(device_path, O_RDWR);
    if (i2c_fd < 0) {
        return -errno;
    }

    if (ioctl(i2c_fd, I2C_SLAVE, LTR303_ADDR) < 0) {
        // Spara felet innan close(), som annars kan ändra errno.
        int saved_errno = errno;
        close(i2c_fd);
        i2c_fd = -1;
        errno = saved_errno;
        return -errno;
    }

    // Börja i standby och ställ standardvärden: 100 ms, 500 ms och gain 1x.
    if (configure_defaults() < 0) {
        // Behåll orsaken till felet när adaptern stängs efter misslyckad init.
        int saved_errno = errno;
        close(i2c_fd);
        i2c_fd = -1;
        errno = saved_errno;
        return -errno;
    }

    return 0;
}

int32_t set_active(void)
{
    return update_bits(LTR303_REG_ALS_CONTR, LTR303_ALS_MODE_MASK, 0, 1);
}

int32_t set_inactive(void)
{
    return update_bits(LTR303_REG_ALS_CONTR, LTR303_ALS_MODE_MASK, 0, 0);
}

int32_t set_state(int state)
{
    // De enda tillåtna värdena motsvarar active=1 och standby=0.
    if (state == 1) {
        return set_active();
    }
    if (state == 0) {
        return set_inactive();
    }

    errno = EINVAL;
    return -errno;
}

int32_t reset_sensor(void)
{
    if (set_inactive() < 0) {
        return -errno;
    }

    // Bit 1 i ALS_CONTR startar sensorns mjukvaruåterställning.
    if (update_bits(LTR303_REG_ALS_CONTR, LTR303_ALS_SW_RESET_MASK, 1, 1) < 0) {
        return -errno;
    }

    // Ge sensorn tid att återgå till sitt startläge innan registren skrivs om.
    struct timespec reset_delay = {.tv_sec = 0, .tv_nsec = 10000000L};
    while (nanosleep(&reset_delay, &reset_delay) < 0) {
        if (errno != EINTR) {
            return -errno;
        }
    }

    return configure_defaults();
}

int32_t set_integration_time(uint8_t time)
{
    if (time > 7) {
        errno = EINVAL;
        return -errno;
    }

    return update_bits(LTR303_REG_ALS_MEAS_RATE,
                       LTR303_INTEGRATION_TIME_MASK,
                       LTR303_INTEGRATION_TIME_SHIFT, time);
}

int32_t set_measurement_rate(uint8_t time)
{
    if (time > 7) {
        errno = EINVAL;
        return -errno;
    }

    return update_bits(LTR303_REG_ALS_MEAS_RATE,
                       LTR303_MEAS_RATE_MASK, 0, time);
}

int32_t set_gain(uint8_t gain)
{
    if (gain > 7) {
        errno = EINVAL;
        return -errno;
    }

    return update_bits(LTR303_REG_ALS_CONTR,
                       LTR303_ALS_GAIN_MASK, LTR303_ALS_GAIN_SHIFT, gain);
}

int32_t get_gain(void)
{
    int32_t gain_code = read_byte(LTR303_REG_ALS_CONTR);
    if (gain_code < 0) {
        return gain_code;
    }

    gain_code = (gain_code & LTR303_ALS_GAIN_MASK) >> LTR303_ALS_GAIN_SHIFT;
    switch (gain_code) {
        case 0:
            return 1;
        case 1:
            return 2;
        case 2:
            return 4;
        case 3:
            return 8;
        case 6:
            return 48;
        case 7:
            return 96;
        default:
            errno = EINVAL;
            return -errno;
    }
}

int32_t has_new_data(void)
{
    // status innehåller både data-ready- och data-invalid-bitarna.
    int32_t status = read_byte(LTR303_REG_ALS_STATUS);
    if (status < 0) {
        return status;
    }

    return (status & LTR303_STATUS_DATA_READY) != 0 &&
           (status & LTR303_STATUS_DATA_INVALID) == 0;
}

int32_t data_valid(void)
{
    // status innehåller både data-ready- och data-invalid-bitarna.
    int32_t status = read_byte(LTR303_REG_ALS_STATUS);
    if (status < 0) {
        return status;
    }

    return (status & LTR303_STATUS_DATA_INVALID) == 0;
}

uint16_t sample_data_ch1(void)
{
    // CH1-registerparet: låg byte först, därefter hög byte.
    return sample_channel(LTR303_REG_ALS_DATA_CH1_0,
                          LTR303_REG_ALS_DATA_CH1_1);
}

uint16_t sample_data_ch0(void)
{
    // CH0-registerparet: låg byte först, därefter hög byte.
    return sample_channel(LTR303_REG_ALS_DATA_CH0_0,
                          LTR303_REG_ALS_DATA_CH0_1);
}
