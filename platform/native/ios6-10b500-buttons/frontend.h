/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_IOS6_BUTTONS_FRONTEND_H
#define APPLEHV_IOS6_BUTTONS_FRONTEND_H
#include <stdint.h>
#define IOS6_BUTTONS_MASK 3u
#define IOS6_BUTTONS_DELAY_US 14000u
#define IOS6_BUTTONS_POLL_US 5000u
/* An original TWO-input virtual frontend, never a GPIO/physical IRQ provider. */
typedef struct {
    void *owner;
    uint32_t active, enabled, generation, counter, pending, reads, notifications;
} Ios6ButtonsState;
typedef struct {
    int (*snapshot)(void *, uint32_t *, uint32_t *);
    int (*poll_after)(void *, uint32_t);
    int (*read_after)(void *, uint32_t);
    void (*cancel)(void *);
    void (*emit)(void *, unsigned, unsigned);
} Ios6ButtonsOps;
int ios6_buttons_admit(Ios6ButtonsState *, const Ios6ButtonsOps *, void *);
int ios6_buttons_enable(Ios6ButtonsState *, const Ios6ButtonsOps *, void *, int);
int ios6_buttons_poll(Ios6ButtonsState *, const Ios6ButtonsOps *, void *);
int ios6_buttons_read(Ios6ButtonsState *, const Ios6ButtonsOps *, void *);
void ios6_buttons_quiesce(Ios6ButtonsState *, const Ios6ButtonsOps *, void *);
int ios6_buttons_input(unsigned, uint32_t, uint32_t *);
#endif
