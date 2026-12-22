#ifndef LTR303_H
#define LTR303_H

#include <stdint.h>

// Sensorns 7-bit I2C-adress och de register som används i drivrutinen.
#define LTR303_ADDR 0x29

#define LTR303_REG_ALS_CONTR 0x80
#define LTR303_REG_ALS_MEAS_RATE 0x85
#define LTR303_REG_ALS_DATA_CH1_0 0x88
#define LTR303_REG_ALS_DATA_CH1_1 0x89
#define LTR303_REG_ALS_DATA_CH0_0 0x8A
#define LTR303_REG_ALS_DATA_CH0_1 0x8B
#define LTR303_REG_ALS_STATUS 0x8C

#define LTR303_ALS_MODE_MASK 0x01
#define LTR303_ALS_SW_RESET_MASK 0x02
#define LTR303_ALS_GAIN_MASK 0x1C
#define LTR303_ALS_GAIN_SHIFT 2
#define LTR303_MEAS_RATE_MASK 0x07
#define LTR303_INTEGRATION_TIME_MASK 0x38
#define LTR303_INTEGRATION_TIME_SHIFT 3

#define LTR303_STATUS_DATA_READY (1u << 2)
#define LTR303_STATUS_DATA_INVALID (1u << 7)

// Anropas först. Förutsätter att /dev/i2c-N finns och är åtkomlig och att
// sensorn svarar på adress 0x29. adapter_nr är numret i enhetsnamnet, till
// exempel 1 för /dev/i2c-1. Vid framgång öppnas adaptern och sensorn aktiveras;
// funktionen returnerar 0, annars -errno.
int32_t init(int adapter_nr);

// Efter init(): aktiverar sensorn. Returnerar 0 vid framgång, annars -errno.
int32_t set_active(void);

// Efter init(): sätter sensorn i standby. Returnerar 0 vid framgång, annars -errno.
int32_t set_inactive(void);

// Efter init() kan state vara 1 (aktiv) eller 0 (standby). Returnerar 0
// om läget ändrades; ogiltigt värde eller I2C-fel ger -errno.
int32_t set_state(int state);

// Gör en mjukvaruåterställning och ställer sedan in standardvärdena
// (100 ms integration, 500 ms mättakt, gain 1x) och aktiverar sensorn.
int32_t reset_sensor(void);

// time är sensorns registerkod 0..7, inte ett antal millisekunder.
// Integrationstiden ändras utan att mättakten påverkas. Returnerar 0
// om skrivningen lyckas och -errno om koden är ogiltig eller I2C fallerar.
int32_t set_integration_time(uint8_t time);

// time är sensorns registerkod 0..7, inte ett antal millisekunder.
// Mättakten ändras utan att integrationstiden påverkas. Returnerar 0
// om skrivningen lyckas och -errno om koden är ogiltig eller I2C fallerar.
int32_t set_measurement_rate(uint8_t time);

// gain är sensorns registerkod 0..7; övriga kontrollbitar bevaras.
// Returnerar 0 vid lyckad skrivning eller -errno vid fel.
int32_t set_gain(uint8_t gain);

// Efter init() läser denna statusregistret: 1 betyder att nya, giltiga
// mätvärden finns, 0 att de inte finns ännu och negativt värde ett I2C-fel
// (-errno).
int32_t has_new_data(void);


//Returnerar 1 om senaste data är giltig, annars 0.
int32_t data_valid(void);

//Returnerar den gain som den senaste mätningen gjordes med, som faktor (1–96). Läs databladet för att hitta var den informationen finns.
int32_t get_gain(void);

// Efter init(), när sensorn är aktiv, läser funktionen kanalens två byte
// och lämnar råvärdet som ett 16-bitars tal. CH1 är IR-känslig. Vid I2C-fel
// returneras UINT16_MAX och errno sätts; kontrollera errno eftersom 0xffff
// också kan vara ett giltigt mätvärde.
uint16_t sample_data_ch1(void);

// Samma returregler som sample_data_ch1(). CH0 mäter synligt ljus plus IR.
uint16_t sample_data_ch0(void);

#endif
