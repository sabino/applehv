/* SPDX-License-Identifier: MIT */
#include "gic_core.h"

int ahv_gic_probe(AhvGicView *view, AhvGicMap map, AhvGicRead read32,
                  void *context)
{
    if (!view || !map || !read32) return 0;
    view->distributor = 0;
    view->cpu_interface = 0;
    view->typer = 0;
    view->interrupt_count = 0;
    uintptr_t distributor = map(context, AHV_A64_GICD_PHYS,
                                AHV_A64_GIC_WINDOW);
    uintptr_t cpu_interface = map(context, AHV_A64_GICC_PHYS,
                                  AHV_A64_GIC_WINDOW);
    if (!distributor || !cpu_interface || distributor == cpu_interface) return 0;
    uint32_t typer = read32(context, distributor, AHV_GICD_TYPER);
    /* 96 IDs are needed for the A64's SPI 62 (GIC ID 94). */
    if (typer == UINT32_MAX || (typer & 31u) < 2u) return 0;
    view->distributor = distributor;
    view->cpu_interface = cpu_interface;
    view->typer = typer;
    view->interrupt_count = ((typer & 31u) + 1u) * 32u;
    return 1;
}

#define MMC2_BIT (UINT32_C(1) << (AHV_GIC_MMC2_ID % 32u))
#define MMC2_BYTE_SHIFT ((AHV_GIC_MMC2_ID % 4u) * 8u)
#define MMC2_CFG_SHIFT ((AHV_GIC_MMC2_ID % 16u) * 2u)

/* GICv2 ITARGETSR is RAZ/WI when TYPER advertises one CPU. The sole
 * interface is then the only possible target; multicore hardware needs an
 * explicit CPU0 target and exact readback. */
static int target_ok(const AhvGicView *view, AhvGicRead read32,
                     void *context)
{
    uint32_t target = (read32(context, view->distributor,
                              AHV_GICD_ITARGETSR92) >> MMC2_BYTE_SHIFT) & 0xffu;
    return target == ((((view->typer >> 5) & 7u) == 0u) ? 0u : 1u);
}

static int usable(const AhvGicView *view, AhvGicRead read32,
                  AhvGicWrite write32)
{
    return view && read32 && write32 && view->distributor &&
           view->cpu_interface && view->interrupt_count > AHV_GIC_MMC2_ID;
}

int ahv_gic_mmc2_prepare(const AhvGicView *view, AhvGicRead read32,
                         AhvGicWrite write32, void *context)
{
    if (!usable(view, read32, write32)) return 0;
    const uintptr_t d = view->distributor;
    const uintptr_t c = view->cpu_interface;
    if (!(read32(context, d, AHV_GICD_CTLR) & 1u) ||
        !(read32(context, c, AHV_GICC_CTLR) & 1u) ||
        (read32(context, c, AHV_GICC_PMR) & 0xffu) < 0xa0u) return 0;

    /* Preserve every neighboring SPI field in shared words. */
    write32(context, d, AHV_GICD_ICENABLER2, MMC2_BIT);
    uint32_t priority = read32(context, d, AHV_GICD_IPRIORITYR92);
    uint32_t config = read32(context, d, AHV_GICD_ICFGR80);
    if (((view->typer >> 5) & 7u) != 0u) {
        uint32_t target = read32(context, d, AHV_GICD_ITARGETSR92);
        target = (target & ~(0xffu << MMC2_BYTE_SHIFT)) |
                 (1u << MMC2_BYTE_SHIFT); /* CPU 0 only. */
        write32(context, d, AHV_GICD_ITARGETSR92, target);
    }
    priority = (priority & ~(0xffu << MMC2_BYTE_SHIFT)) |
               (0xa0u << MMC2_BYTE_SHIFT);
    config &= ~(3u << MMC2_CFG_SHIFT); /* level, 1-N */
    write32(context, d, AHV_GICD_IPRIORITYR92, priority);
    write32(context, d, AHV_GICD_ICFGR80, config);
    return target_ok(view, read32, context) &&
           ((read32(context, d, AHV_GICD_IPRIORITYR92) >> MMC2_BYTE_SHIFT) &
            0xffu) == 0xa0u &&
           ((read32(context, d, AHV_GICD_ICFGR80) >> MMC2_CFG_SHIFT) &
            3u) == 0u;
}

int ahv_gic_mmc2_enable(const AhvGicView *view, AhvGicRead read32,
                        AhvGicWrite write32, void *context)
{
    if (!usable(view, read32, write32) ||
        !target_ok(view, read32, context) ||
        ((read32(context, view->distributor, AHV_GICD_IPRIORITYR92) >>
          MMC2_BYTE_SHIFT) & 0xffu) != 0xa0u ||
        ((read32(context, view->distributor, AHV_GICD_ICFGR80) >>
          MMC2_CFG_SHIFT) & 3u) != 0u) return 0;
    write32(context, view->distributor, AHV_GICD_ISENABLER2, MMC2_BIT);
    return !!(read32(context, view->distributor,
                     AHV_GICD_ISENABLER2) & MMC2_BIT);
}

void ahv_gic_mmc2_disable(const AhvGicView *view, AhvGicWrite write32,
                          void *context)
{
    if (view && write32 && view->distributor &&
        view->interrupt_count > AHV_GIC_MMC2_ID)
        write32(context, view->distributor, AHV_GICD_ICENABLER2, MMC2_BIT);
}
