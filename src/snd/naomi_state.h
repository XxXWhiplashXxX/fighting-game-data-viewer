/* the viewer's stand-in for the port's naomi_state.h: only what snd_nl.c uses */
#ifndef NAOMI_STATE_H
#define NAOMI_STATE_H
#include <stddef.h>
typedef void (*STATE_ADD)(void* p, size_t n, const char* name);
void snd_state(STATE_ADD add);
extern int board_resim;
extern unsigned board_runs;
#endif
