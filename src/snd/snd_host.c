/* The viewer's side of the mod's sound code: the ROM it reads and the few host calls it makes. */
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "naomi_host.h"
#include "snd.h"
#include "naomi_state.h"
#include "mvc2_snd.h"

int board_resim = 0;
unsigned board_runs = 0;
uint32_t host_ram_size = 0;
static unsigned frame_no;
static const uint8_t* rom;
static uint32_t rom_len;

void host_log(const char* fmt, ...) { (void)fmt; }
unsigned host_frame(void) { return frame_no; }
void* host_keep_block(size_t size) { return calloc(1, size); }
const char* config_get(const char* key) { (void)key; return NULL; }
void config_set(const char* key, const char* value) { (void)key; (void)value; }
int naomi_rom_read(uint32_t offset, void* dst, uint32_t size) {
    if (!rom || offset >= rom_len || size > rom_len - offset) return 0;
    memcpy(dst, rom + offset, size);
    return 1;
}
uint32_t naomi_rom_size(void) { return rom_len; }
void s3l_stage(void) {}
void s3l_state(STATE_ADD add) { (void)add; }
void snd_set_sync(void (*fn)(void));

void mvc2_snd_rom(const uint8_t* image, uint32_t size) { rom = image; rom_len = size; }
int mvc2_snd_frame(const int16_t** out) { int n = snd_frame(out); frame_no++; board_runs++; return n; }
