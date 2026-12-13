/* SPDX-License-Identifier: MIT
 * QEMU virt only: hard-coded PL011 base is NOT a PinePhone UART address.
 * No guest entry, stage-2 mapping, interrupt controller or hypervisor is implemented.
 */
#include <stdint.h>
#define UART_BASE UINT64_C(0x09000000)
static volatile uint32_t *const dr=(volatile uint32_t *)(UART_BASE+0x00);
static volatile uint32_t *const fr=(volatile uint32_t *)(UART_BASE+0x18);
static void putc_uart(char c) {while(*fr & (1u<<5)) {} *dr=(uint32_t)(unsigned char)c;}
static void puts_uart(const char *s) {while(*s) putc_uart(*s++);}
static void hex(uint64_t n) {
    static const char digits[]="0123456789abcdef";
    puts_uart("0x");for(int i=60;i>=0;i-=4)putc_uart(digits[(n>>i)&15]);
}
void probe_main(void) {
    uint64_t el,pfr,mmfr;
    __asm__ volatile("mrs %0, CurrentEL":"=r"(el));
    __asm__ volatile("mrs %0, ID_AA64PFR0_EL1":"=r"(pfr));
    __asm__ volatile("mrs %0, ID_AA64MMFR0_EL1":"=r"(mmfr));
    puts_uart("APPLEHV QEMU-VIRT CAPABILITY PROBE v1\nCurrentEL=");hex(el);
    puts_uart("\nID_AA64PFR0_EL1=");hex(pfr);
    puts_uart("\nID_AA64MMFR0_EL1=");hex(mmfr);
    puts_uart("\nEL1_field=");hex((pfr>>4)&15);
    puts_uart("\nEL2_field=");hex((pfr>>8)&15);
    if(el==8 && ((pfr>>4)&15)==2) puts_uart("\nEL2_AND_AARCH32_EL1_ADVERTISED\n");
    else puts_uart("\nREQUIRED_ENTRY_OR_CAPABILITY_NOT_PRESENT\n");
    puts_uart("NO_GUEST_EXECUTED; NO_STAGE2; NOT_A_HYPERVISOR\n");
}
