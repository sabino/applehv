/* SPDX-License-Identifier: MIT
 * Portable synthetic device contracts. These are NOT Apple register models.
 */
#ifndef APPLEHV_CORE_H
#define APPLEHV_CORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define AHV_MAX_REGIONS 32u
#define AHV_MAX_EVENTS 64u
#define AHV_UART_CAPACITY 256u

typedef enum {
    AHV_OK=0, AHV_UNMAPPED, AHV_BOUNDS, AHV_ALIGNMENT, AHV_WIDTH,
    AHV_READ_ONLY, AHV_OVERLAP, AHV_CAPACITY, AHV_INVALID, AHV_TIME
} ahv_status;
const char *ahv_status_name(ahv_status status);
typedef ahv_status (*ahv_read_fn)(void *, uint64_t, unsigned, uint64_t *);
typedef ahv_status (*ahv_write_fn)(void *, uint64_t, unsigned, uint64_t);
typedef struct {
    uint64_t base, size;
    const char *name;
    uint8_t *ram;
    bool readonly;
    void *opaque;
    ahv_read_fn read;
    ahv_write_fn write;
} ahv_region;
typedef struct {
    uint64_t sequence, address, value;
    unsigned width;
    bool write;
    const char *region;
    ahv_status status;
} ahv_access;
typedef void (*ahv_trace_fn)(void *, const ahv_access *);
typedef struct {
    ahv_region regions[AHV_MAX_REGIONS];
    size_t count;
    uint64_t sequence;
    ahv_trace_fn trace;
    void *trace_opaque;
} ahv_bus;
void ahv_bus_init(ahv_bus *bus, ahv_trace_fn trace, void *opaque);
ahv_status ahv_bus_map(ahv_bus *bus, ahv_region region);
ahv_status ahv_bus_read(ahv_bus *bus, uint64_t address, unsigned width, uint64_t *value);
ahv_status ahv_bus_write(ahv_bus *bus, uint64_t address, unsigned width, uint64_t value);

typedef struct {uint64_t at_ns, sequence; uint32_t kind, payload;} ahv_event;
typedef struct {
    uint64_t now_ns, next_sequence;
    ahv_event events[AHV_MAX_EVENTS];
    size_t count;
} ahv_clock;
void ahv_clock_init(ahv_clock *clock);
ahv_status ahv_clock_schedule(ahv_clock *clock, uint64_t at_ns, uint32_t kind, uint32_t payload);
/* Pops the earliest event <= until_ns. With no event, advances to until_ns. */
ahv_status ahv_clock_next(ahv_clock *clock, uint64_t until_ns, ahv_event *event, bool *found);

typedef struct {uint32_t pending, mask;} ahv_irq;
void ahv_irq_set(ahv_irq *irq, unsigned line, bool level);
bool ahv_irq_asserted(const ahv_irq *irq);
typedef struct {uint8_t data[AHV_UART_CAPACITY]; size_t used;} ahv_uart;
ahv_status ahv_uart_read(void *opaque, uint64_t offset, unsigned width, uint64_t *value);
ahv_status ahv_uart_write(void *opaque, uint64_t offset, unsigned width, uint64_t value);
typedef struct {
    uint64_t now_ns, deadline_ns;
    bool armed, pending;
    ahv_irq *irq;
    unsigned line;
} ahv_timer;
void ahv_timer_init(ahv_timer *timer, ahv_irq *irq, unsigned line);
ahv_status ahv_timer_advance(ahv_timer *timer, uint64_t now_ns);
ahv_status ahv_timer_read(void *opaque, uint64_t offset, unsigned width, uint64_t *value);
ahv_status ahv_timer_write(void *opaque, uint64_t offset, unsigned width, uint64_t value);
#endif
