/* Minimal 16-bit protected-mode-ish x86 (386 subset) interpreter for
 * running Win16 NE DLL code as a reference oracle. Not part of the
 * deliverable. */
#ifndef CPU_H
#define CPU_H
#include <stdint.h>

#define MAXSEL 4096
#define MEMSIZE (64u*1024u*1024u)

enum { EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI };
enum { ES, CS, SS, DS, FS, GS };

typedef struct {
    uint32_t r[8];
    uint16_t s[6];
    uint16_t ip;
    uint32_t cf, pf, af, zf, sf, of, df, ifl, tf;
    uint64_t icount;
} CPU;

extern CPU cpu;
extern uint8_t *mem;
extern uint32_t selbase[MAXSEL];
extern uint32_t sellimit[MAXSEL];
extern uint8_t selused[MAXSEL];

/* thunk selector: far calls into it dispatch to host functions */
#define THUNK_SEL 0x0fff
typedef void (*thunkfn)(void);
extern thunkfn thunks[1024];
extern const char *thunkname[1024];
extern int nthunks;
int add_thunk(const char *name, thunkfn f);

uint32_t lin(uint16_t sel, uint16_t off);
uint8_t rd8(uint16_t s, uint16_t o);
uint16_t rd16(uint16_t s, uint16_t o);
uint32_t rd32(uint16_t s, uint16_t o);
void wr8(uint16_t s, uint16_t o, uint8_t v);
void wr16(uint16_t s, uint16_t o, uint16_t v);
void wr32(uint16_t s, uint16_t o, uint32_t v);

void push16(uint16_t v);
uint16_t pop16(void);

uint16_t alloc_sel(uint32_t size, int count);
void run_until(uint16_t cs, uint16_t ip);
void emu_fatal(const char *fmt, ...);
extern int trace;
extern uint32_t *covcount;
extern uint16_t bp_cs; extern void (*bp_hook)(uint16_t ip);
#endif
