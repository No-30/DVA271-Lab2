#ifndef LTR303_H
#define LTR303_H
int32_t init(int adapter_nr);
int32_t set_active(void);
int32_t has_new_data(void);
uint16_t sample_data_ch1(void);
uint16_t sample_data_ch0(void);

#endif //↑ ↑ ↓ ↓ ← → ← → B A (Start)