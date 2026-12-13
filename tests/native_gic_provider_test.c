/* SPDX-License-Identifier: MIT */
#include "gic_core.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    unsigned maps;
    unsigned reads;
    uintptr_t physical[2];
    uint32_t lengths[2];
    uint32_t typer;
    unsigned fail_map;
} Fixture;

typedef struct {
    uint32_t distributor[AHV_A64_GIC_WINDOW / 4u];
    uint32_t cpu[AHV_A64_GIC_WINDOW / 4u];
    uint32_t enabled;
    unsigned writes;
    uint32_t first_offset;
    int suppress_target_readback;
} SpiFixture;

static uint32_t spi_read(void *context, uintptr_t mapped, uint32_t offset)
{
    SpiFixture *fixture = context;
    assert(offset < AHV_A64_GIC_WINDOW && !(offset & 3u));
    if (mapped == 0x10000000u) {
        if (offset == AHV_GICD_ISENABLER2) return fixture->enabled;
        if (offset == AHV_GICD_ITARGETSR92 &&
            fixture->suppress_target_readback) return 0;
        return fixture->distributor[offset / 4u];
    }
    assert(mapped == 0x10001000u);
    return fixture->cpu[offset / 4u];
}

static void spi_write(void *context, uintptr_t mapped, uint32_t offset,
                      uint32_t value)
{
    SpiFixture *fixture = context;
    assert(mapped == 0x10000000u && offset < AHV_A64_GIC_WINDOW &&
           !(offset & 3u));
    if (!fixture->writes) fixture->first_offset = offset;
    fixture->writes++;
    if (offset == AHV_GICD_ICENABLER2) fixture->enabled &= ~value;
    else if (offset == AHV_GICD_ISENABLER2) fixture->enabled |= value;
    else fixture->distributor[offset / 4u] = value;
}

static uintptr_t map(void *context, uintptr_t physical, uint32_t bytes)
{
    Fixture *fixture = context;
    unsigned index = fixture->maps++;
    assert(index < 2);
    fixture->physical[index] = physical;
    fixture->lengths[index] = bytes;
    if (fixture->fail_map == index + 1) return 0;
    return 0x10000000u + index * 0x1000u;
}

static uint32_t read32(void *context, uintptr_t mapped, uint32_t offset)
{
    Fixture *fixture = context;
    fixture->reads++;
    assert(mapped == 0x10000000u);
    assert(offset == AHV_GICD_TYPER);
    return fixture->typer;
}

int main(void)
{
    AhvGicView view = {0};
    Fixture fixture = {.typer = 8};
    assert(ahv_gic_probe(&view, map, read32, &fixture));
    assert(fixture.maps == 2 && fixture.reads == 1);
    assert(fixture.physical[0] == AHV_A64_GICD_PHYS);
    assert(fixture.physical[1] == AHV_A64_GICC_PHYS);
    assert(fixture.lengths[0] == 0x1000 && fixture.lengths[1] == 0x1000);
    assert(view.distributor == 0x10000000u &&
           view.cpu_interface == 0x10001000u);
    assert(view.typer == 8 && view.interrupt_count == 288);

    fixture = (Fixture){.typer = 1};
    assert(!ahv_gic_probe(&view, map, read32, &fixture));
    assert(view.distributor == 0 && view.interrupt_count == 0);
    fixture = (Fixture){.typer = UINT32_MAX};
    assert(!ahv_gic_probe(&view, map, read32, &fixture));
    fixture = (Fixture){.typer = 8, .fail_map = 2};
    assert(!ahv_gic_probe(&view, map, read32, &fixture));
    assert(fixture.reads == 0);
    assert(!ahv_gic_probe(0, map, read32, &fixture));
    assert(!ahv_gic_probe(&view, 0, read32, &fixture));
    assert(!ahv_gic_probe(&view, map, 0, &fixture));

    view = (AhvGicView){.distributor = 0x10000000u,
                        .cpu_interface = 0x10001000u,
                        .typer = 0x468u, /* Four CPU interfaces. */
                        .interrupt_count = 288u};
    SpiFixture spi = {0};
    spi.distributor[AHV_GICD_CTLR / 4u] = 1;
    spi.cpu[AHV_GICC_CTLR / 4u] = 1;
    spi.cpu[AHV_GICC_PMR / 4u] = 0xfe;
    spi.distributor[AHV_GICD_ITARGETSR92 / 4u] = 0x11223344u;
    spi.distributor[AHV_GICD_IPRIORITYR92 / 4u] = 0x55667788u;
    spi.distributor[AHV_GICD_ICFGR80 / 4u] = UINT32_MAX;
    spi.enabled = UINT32_MAX;
    assert(ahv_gic_mmc2_prepare(&view, spi_read, spi_write, &spi));
    assert(spi.first_offset == AHV_GICD_ICENABLER2);
    assert(!(spi.enabled & (1u << 30)));

    /* QEMU's one-CPU GICv2 has architecturally RAZ/WI ITARGETSR. */
    view.typer = 0x408u;
    SpiFixture single = spi;
    single.writes = 0;
    single.distributor[AHV_GICD_ITARGETSR92 / 4u] = 0;
    single.distributor[AHV_GICD_IPRIORITYR92 / 4u] = 0;
    single.distributor[AHV_GICD_ICFGR80 / 4u] = 0;
    assert(ahv_gic_mmc2_prepare(&view, spi_read, spi_write, &single));
    assert(single.distributor[AHV_GICD_ITARGETSR92 / 4u] == 0);
    assert(single.distributor[AHV_GICD_IPRIORITYR92 / 4u] == 0x00a00000u);
    assert(ahv_gic_mmc2_enable(&view, spi_read, spi_write, &single));
    assert(single.enabled & (1u << 30));

    view.typer = 0x468u;
    assert(spi.distributor[AHV_GICD_ITARGETSR92 / 4u] == 0x11013344u);
    assert(spi.distributor[AHV_GICD_IPRIORITYR92 / 4u] == 0x55a07788u);
    assert(spi.distributor[AHV_GICD_ICFGR80 / 4u] == 0xcfffffffu);
    assert(ahv_gic_mmc2_enable(&view, spi_read, spi_write, &spi));
    assert(spi.enabled & (1u << 30));
    ahv_gic_mmc2_disable(&view, spi_write, &spi);
    assert(!(spi.enabled & (1u << 30)));

    SpiFixture bad = spi;
    bad.writes = 0;
    bad.cpu[AHV_GICC_PMR / 4u] = 0x80;
    assert(!ahv_gic_mmc2_prepare(&view, spi_read, spi_write, &bad));
    assert(bad.writes == 0);
    bad = spi;
    bad.writes = 0;
    bad.suppress_target_readback = 1;
    assert(!ahv_gic_mmc2_prepare(&view, spi_read, spi_write, &bad));
    view.interrupt_count = AHV_GIC_MMC2_ID;
    bad.writes = 0;
    assert(!ahv_gic_mmc2_prepare(&view, spi_read, spi_write, &bad));
    assert(bad.writes == 0);
    puts("NATIVE_GIC_PROVIDER_GATE_PASS");
    return 0;
}
