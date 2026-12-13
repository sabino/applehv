/* SPDX-License-Identifier: MIT
 * Bounded A64 GICv2 mapping and MMC2 SPI gate for an IOKit controller.
 */
#ifndef AHV_PINEPHONE_XNU_GIC_CORE_H
#define AHV_PINEPHONE_XNU_GIC_CORE_H

#include <stdint.h>

enum {
    AHV_A64_GICD_PHYS = 0x01c81000u,
    AHV_A64_GICC_PHYS = 0x01c82000u,
    AHV_A64_GIC_WINDOW = 0x1000u,
    AHV_GICD_TYPER = 0x004u,
    AHV_GICD_CTLR = 0x000u,
    AHV_GICD_ISENABLER2 = 0x108u,
    AHV_GICD_ICENABLER2 = 0x188u,
    AHV_GICD_IPRIORITYR92 = 0x45cu,
    AHV_GICD_ITARGETSR92 = 0x85cu,
    AHV_GICD_ICFGR80 = 0xc14u,
    AHV_GICC_CTLR = 0x000u,
    AHV_GICC_PMR = 0x004u,
    AHV_GICC_EOIR = 0x010u,
    AHV_GIC_MMC2_SPI = 62u,
    AHV_GIC_MMC2_ID = 94u,
};

typedef uintptr_t (*AhvGicMap)(void *context, uintptr_t physical,
                               uint32_t bytes);
typedef uint32_t (*AhvGicRead)(void *context, uintptr_t mapped,
                              uint32_t offset);
typedef void (*AhvGicWrite)(void *context, uintptr_t mapped,
                            uint32_t offset, uint32_t value);

typedef struct {
    uintptr_t distributor;
    uintptr_t cpu_interface;
    uint32_t typer;
    uint32_t interrupt_count;
} AhvGicView;

/* Never writes a GIC register or claims a peripheral vector. */
int ahv_gic_probe(AhvGicView *view, AhvGicMap map, AhvGicRead read32,
                  void *context);

/* Configure only A64 MMC2's level-high SPI 62 (absolute GIC ID 94).
 * Requires already enabled GICD/GICC routing, as used by the clock PPI.
 * The line remains masked until ahv_gic_mmc2_enable() succeeds.
 */
int ahv_gic_mmc2_prepare(const AhvGicView *view, AhvGicRead read32,
                         AhvGicWrite write32, void *context);
int ahv_gic_mmc2_enable(const AhvGicView *view, AhvGicRead read32,
                        AhvGicWrite write32, void *context);
void ahv_gic_mmc2_disable(const AhvGicView *view, AhvGicWrite write32,
                          void *context);

#endif
