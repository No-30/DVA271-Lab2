#ifndef THREAD_H
#define THREAD_H

#include <stdbool.h>
#include <stdint.h>

int workers_init(void);
int workers_start(void);
void workers_request_stop(void);
bool workers_stopping(void);
int workers_set_gain(uint8_t gain_code, int32_t *gain_factor);
int workers_join(void);
bool workers_failed(void);
void workers_print_statistics(void);
int workers_destroy(void);

#endif
