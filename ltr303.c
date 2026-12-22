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

// init() använder denna globala filbeskrivning för alla I2C-anrop.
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

// Hämtar ett registervärde och lägger in bitgruppen setting på rätt plats.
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

// Kombinerar sensorns två byte till ett enda 16-bitars värde.
// LTR-303 skickar låg byte först; flytta upp high och lägg till low.
static uint16_t combine_bytes(uint8_t low, uint8_t high)
{
    return (uint16_t)(((uint16_t)high << 8) | low);//bitshifta vänster 8 steg och OR:a med low
}

// Läser båda register och kombinerar dem till kanalens råvärde.
// low_reg och high_reg är kanalens register för låg respektive hög byte.
// Läs båda och kombinera dem. UINT16_MAX tillsammans med errno != 0
// betyder att en läsning misslyckades.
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

// Öppnar I2C-adaptern, väljer sensorn och aktiverar den med startvärden.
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

    // Skriv samma värde som i2cset -y N 0x29 0x80 0x01 efter adapteröppning.
    if (write_byte(LTR303_REG_ALS_CONTR, 0x01) < 0) {
        int saved_errno = errno;
        close(i2c_fd);
        i2c_fd = -1;
        errno = saved_errno;
        return -errno;
    }

    if (set_gain(0) < 0) {
        int saved_errno = errno;
        close(i2c_fd);
        i2c_fd = -1;
        errno = saved_errno;
        return -errno;
    }
    return 0;
}

// Sätter sensorns ON-bit i kontrollregistret.
int32_t set_active(void)
{
    return update_bits(LTR303_REG_ALS_CONTR, LTR303_ALS_MODE_MASK, 0, 1);
}

// Tar bort sensorns ON-bit och flyttar sensorn till standby.
int32_t set_inactive(void)
{
    return update_bits(LTR303_REG_ALS_CONTR, LTR303_ALS_MODE_MASK, 0, 0);
}

// Hjälpfunktion som bara tillåter 1 för aktiv och 0 för standby.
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

// Kontrollerar och ändrar gain-fältet i kontrollregistret.
int32_t set_gain(uint8_t gain)
{
    if (gain > 7) {
        errno = EINVAL;
        return -errno;
    }

    return update_bits(LTR303_REG_ALS_CONTR,
                       LTR303_ALS_GAIN_MASK, LTR303_ALS_GAIN_SHIFT, gain);
}

// Läser registerkoden och översätter den till en gain-faktor.
int32_t get_gain(void)
{
    static const int32_t gain_values[8] = {1, 2, 4, 8, 0, 0, 48, 96};
    int32_t gain_code = read_byte(LTR303_REG_ALS_CONTR);
    if (gain_code < 0) {
        return gain_code;
    }

    gain_code = (gain_code & LTR303_ALS_GAIN_MASK) >> LTR303_ALS_GAIN_SHIFT;
    if (gain_values[gain_code] == 0) {
        errno = EINVAL;
        return -errno;
    }
    return gain_values[gain_code];
}

// Returnerar 1 om sensorn har nya giltiga mätdata och annars 0.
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

// Kontrollerar om senaste status visar att datan är giltig.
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
