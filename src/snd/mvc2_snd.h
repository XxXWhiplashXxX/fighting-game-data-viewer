/* MvC2's sound, through the mod's sound driver and AICA emulation (AGPL-3.0, from the mvc2-mediums-mod PC port) */
#ifndef MVC2_SND_H
#define MVC2_SND_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void mvc2_snd_rom(const uint8_t* image, uint32_t size);   /* the ROM board's address space */
int mvc2_snd_frame(const int16_t** out);                    /* one game frame of stereo 44100 Hz samples */
int32_t nlsndInit(const void* driver, int32_t mode);
int32_t nlsndPackLoad(const void* pack, int32_t port);
int32_t nlsndPackFree(int32_t port);
int32_t nlsndSeqRequest(uint32_t request);
int32_t nlsndSystemControl(uint16_t pack, uint32_t command, int32_t param);
int32_t nlsndControlChange(uint32_t pack, uint32_t midich, uint32_t command, int32_t param);
void naomi_m1_read(uint32_t src, uint8_t* dst, uint32_t size);
#ifdef __cplusplus
}
#endif
#endif
