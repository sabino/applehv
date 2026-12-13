/* Read-only, one-shot PIO transition probe for the pinned PinePhone image. */
#include <stdint.h>

#define PIO_BASE 0x01c20800u
#define BOARD_READ32 ((uint32_t (*)(void *, uint32_t))0xc068121du)
#define SERIAL_PUTC ((void (*)(int))0xc0160655u)

struct snapshot {
    uint32_t pd0, pd1, pb0, pc0, pc1, pc2, ph0, ph1;
    uint32_t pc, lr, pid, thread;
    uint32_t tick_lo, tick_hi;
};

static volatile struct snapshot before, armed, changed;
static volatile uint32_t state;

static uint32_t read_reg(uint32_t offset)
{
    return BOARD_READ32(0, PIO_BASE + offset);
}

static void take_snapshot(volatile struct snapshot *s)
{
    s->pd0 = read_reg(0x6c);
    s->pd1 = read_reg(0x70);
    s->pb0 = read_reg(0x24);
    s->pc0 = read_reg(0x48);
    s->pc1 = read_reg(0x4c);
    s->pc2 = read_reg(0x50);
    s->ph0 = read_reg(0xfc);
    s->ph1 = read_reg(0x100);
}

static void line(const char *s)
{
    while (*s) SERIAL_PUTC(*s++);
}

static void hex(uint32_t n)
{
    for (int i = 28; i >= 0; i -= 4) {
        unsigned d = (n >> i) & 15u;
        SERIAL_PUTC(d < 10 ? '0' + d : 'a' + d - 10);
    }
}

static void field(const char *name, uint32_t value)
{
    line(name);
    hex(value);
}

static void print_snapshot(const char *prefix, volatile const struct snapshot *s)
{
    line(prefix);
    field(" PD0=", s->pd0);
    field(" PD1=", s->pd1);
    field(" PB0=", s->pb0);
    field(" PC0=", s->pc0);
    field(" PC1=", s->pc1);
    field(" PC2=", s->pc2);
    field(" PH0=", s->ph0);
    field(" PH1=", s->ph1);
    line("\n");
}

void pio_watch_pre(void)
{
    take_snapshot(&before);
    print_snapshot("AppleHV PIO pre-ANX", &before);
}

void pio_watch_arm(void)
{
    take_snapshot(&armed);
    print_snapshot("AppleHV PIO armed", &armed);
    __asm__ volatile("dmb sy" ::: "memory");
    state = 1;
}

static int kernel_ptr(uint32_t p)
{
    return p >= 0xc0000000u && p < 0xf0000000u && !(p & 3u);
}

void pio_watch_tick(void)
{
    if (state != 1) return;
    uint32_t pd0 = read_reg(0x6c), pd1 = read_reg(0x70);
    if (pd0 == armed.pd0 && pd1 == armed.pd1) return;
    take_snapshot(&changed);
    uint32_t thread;
    __asm__ volatile("mov %0, r9" : "=r"(thread));
    changed.thread = thread;
    changed.pc = changed.lr = changed.pid = 0xffffffffu;
    if (kernel_ptr(thread)) {
        uint32_t cpu = *(volatile uint32_t *)(thread + 0x2a0u);
        if (kernel_ptr(cpu)) {
            uint32_t frame = *(volatile uint32_t *)(cpu + 0x88u);
            if (kernel_ptr(frame)) {
                changed.pc = *(volatile uint32_t *)(frame + 0x3cu);
                changed.lr = *(volatile uint32_t *)(frame + 0x38u);
            }
        }
        uint32_t task = *(volatile uint32_t *)(thread + 0x2fcu);
        if (kernel_ptr(task)) {
            uint32_t proc = *(volatile uint32_t *)(task + 0x178u);
            if (kernel_ptr(proc))
                changed.pid = *(volatile uint32_t *)(proc + 0x24u);
        }
    }
    __asm__ volatile("mrrc p15, 0, %0, %1, c14"
                     : "=r"(changed.tick_lo), "=r"(changed.tick_hi));
    __asm__ volatile("dmb sy" ::: "memory");
    state = 2;
}

void pio_watch_report(void)
{
    if (state != 2) return;
    state = 3;
    print_snapshot("AppleHV PIO first-change", &changed);
    line("AppleHV PIO context");
    field(" pc=", changed.pc);
    field(" lr=", changed.lr);
    field(" pid=", changed.pid);
    field(" thread=", changed.thread);
    field(" ticks=", changed.tick_hi);
    line(":");
    hex(changed.tick_lo);
    line("\n");
}
