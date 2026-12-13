/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_XNU_DISPLAY_BACKLIGHT_H
#define APPLEHV_PINEPHONE_XNU_DISPLAY_BACKLIGHT_H

#include <stdint.h>

/* Pointers are Device-mapped registers supplied by the kernel binding. */
typedef struct {
    volatile uint32_t *r_prcm_apb0_gate;    /* A64 0x01f01428 */
    volatile uint32_t *r_prcm_apb0_reset;   /* A64 0x01f014b0 */
    volatile uint32_t *r_pwm_control;       /* A64 0x01f03800 */
    volatile uint32_t *r_pwm_ch0_period;    /* A64 0x01f03804 */
    volatile uint32_t *pl_cfg1;             /* A64 0x01f02c04 */
    volatile uint32_t *ph_cfg1;             /* A64 0x01c20900 */
    volatile uint32_t *ph_data;             /* A64 0x01c2090c */
} AhvPinePhoneBacklightRegisters;

/* 0 deasserts PH10 and stops PWM; 1..1000 selects its PL10 duty cycle. */
int ahv_pinephone_backlight_set(const AhvPinePhoneBacklightRegisters *registers,
                               uint32_t permille);

#endif
