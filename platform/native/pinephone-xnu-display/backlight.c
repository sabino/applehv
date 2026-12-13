/* SPDX-License-Identifier: MIT
 * A64 PinePhone backlight sequence from the board's NuttX LCD initializer.
 */
#include "backlight.h"

#define PWM_PERIOD 1199u
#define PWM_GATE (1u << 6)
#define PWM_ENABLE (1u << 4)
#define PWM_PRESCALE 15u
#define PH10 (1u << 10)
#define PL10_FUNCTION_SHIFT 8u
#define PH10_FUNCTION_SHIFT 8u

static void io_barrier(void)
{
#if defined(__arm__)
    __asm__ volatile("dsb sy" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

int ahv_pinephone_backlight_set(const AhvPinePhoneBacklightRegisters *r,
                               uint32_t permille)
{
    if (r == 0 || r->r_prcm_apb0_gate == 0 ||
        r->r_prcm_apb0_reset == 0 || r->r_pwm_control == 0 ||
        r->r_pwm_ch0_period == 0 ||
        r->pl_cfg1 == 0 || r->ph_cfg1 == 0 || r->ph_data == 0 ||
        permille > 1000u) {
        return -1;
    }

    /* The R_PIO register is readable while gated but ignores writes. NuttX
     * enables its APB0 gate/reset before setting the PL10 PWM mux. */
    *r->r_prcm_apb0_gate |= 1u;
    *r->r_prcm_apb0_reset |= 1u;
    io_barrier();
    if ((*r->r_prcm_apb0_gate & *r->r_prcm_apb0_reset & 1u) == 0) {
        return -1;
    }

    /* PH10 low before adjusting PWM prevents a full-brightness transient. */
    *r->ph_data &= ~PH10;
    *r->ph_cfg1 = (*r->ph_cfg1 & ~(15u << PH10_FUNCTION_SHIFT)) |
                  (1u << PH10_FUNCTION_SHIFT);
    *r->pl_cfg1 = (*r->pl_cfg1 & ~(15u << PL10_FUNCTION_SHIFT)) |
                  (2u << PL10_FUNCTION_SHIFT);
    *r->r_pwm_control &= ~(PWM_GATE | PWM_ENABLE);
    *r->r_pwm_ch0_period = (PWM_PERIOD << 16) |
                           ((PWM_PERIOD * permille) / 1000u);
    io_barrier();

    if (permille != 0) {
        *r->r_pwm_control = (*r->r_pwm_control & ~15u) |
                            PWM_GATE | PWM_ENABLE | PWM_PRESCALE;
        io_barrier();
        *r->ph_data |= PH10;
    }
    io_barrier();
    return ((*r->pl_cfg1 >> PL10_FUNCTION_SHIFT) & 15u) == 2u &&
           ((*r->ph_cfg1 >> PH10_FUNCTION_SHIFT) & 15u) == 1u &&
           ((*r->ph_data & PH10) != 0) == (permille != 0) &&
           (*r->r_pwm_ch0_period & 0xffffu) ==
               (PWM_PERIOD * permille) / 1000u ? 0 : -1;
}
