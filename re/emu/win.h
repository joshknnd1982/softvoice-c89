#ifndef WIN_H
#define WIN_H
#include <stdint.h>
typedef struct {
    int nseg, autodata, cs, ip, heap;
    uint16_t segsel[64];
    uint32_t seglen[64], segmin[64];
    uint16_t entseg[256], entoff[256];
    uint16_t dgroup;
} NEMod;

typedef void (*wave_write_fn)(uint32_t hdr, const uint8_t *data, uint32_t len);
typedef void (*post_fn)(uint16_t hwnd, uint16_t msg, uint16_t w, uint32_t l);
extern wave_write_fn wave_write_hook;
extern post_fn post_hook;
extern int api_log;
extern uint16_t dgroup_sel;
extern uint32_t svwarp_block;

void emu_init(void);
NEMod *ne_load(const char *path);
void emu_setup_stack(void);
void emu_libinit(NEMod *m);
uint32_t emu_call(NEMod *m, uint16_t seg, uint16_t off, const uint16_t *args, int nargs);
uint32_t emu_call_ord(NEMod *m, int ord, const uint16_t *args, int nargs);
uint32_t emu_farbuf(uint32_t size);
uint8_t *farptr(uint32_t fp);
#endif
