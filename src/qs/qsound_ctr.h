#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// QSound DSP at 60 MHz / 2 / 1248 = 24038 Hz
void *qsc_create(void);
void qsc_destroy(void *c);
void qsc_reset(void *c);
void qsc_set_rom(void *c, const uint8_t *data, uint32_t size);
void qsc_write(void *c, uint8_t off, uint8_t data);
uint8_t qsc_read(void *c);
void qsc_render(void *c, int n, int16_t *stereo);
#ifdef __cplusplus
}
#endif
