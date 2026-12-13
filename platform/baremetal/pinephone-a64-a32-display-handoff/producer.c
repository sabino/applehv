/* SPDX-License-Identifier: MIT
 * A one-way, diagnostic handoff from a working NuttX display to an
 * original AArch32 framebuffer payload.  No platform MMIO is changed here.
 */

#include <nuttx/cache.h>

#include <stdint.h>
#include <string.h>

#include "a64_boottrace.h"
#include "handoff.h"
#include "pinephone_display.h"

extern const uint8_t ahv_a32_payload[];
extern const uint32_t ahv_a32_payload_bytes;
extern void ahv_el1_handoff_to_a32(uint32_t descriptor_physical)
    __attribute__((noreturn));

_Static_assert(sizeof(AhvFbHandoff) == AHV_FB_HANDOFF_BYTES,
               "A32 descriptor ABI changed");

void ahv_a64_prepare_a32_handoff(void)
{
  AhvFbHandoff descriptor = {
    .magic = AHV_FB_HANDOFF_MAGIC,
    .version = AHV_FB_HANDOFF_VERSION,
    .size_bytes = AHV_FB_HANDOFF_BYTES,
    .flags = AHV_FB_HANDOFF_FLAGS,
    .framebuffer_base = (uint32_t)(uintptr_t)pinephone_display_base_buffer(),
    .framebuffer_allocation_bytes = pinephone_display_base_buffer_bytes(),
    .width = 720,
    .height = 1440,
    .stride_bytes = 2880,
    .format = AHV_FB_FORMAT_XRGB8888,
    .journal_base = AHV_A32_JOURNAL_BASE,
    .journal_bytes = AHV_A32_JOURNAL_BYTES,
    .payload_base = AHV_A32_PAYLOAD_BASE,
    .payload_bytes = AHV_A32_PAYLOAD_BYTES,
    .stack_base = AHV_A32_STACK_BASE,
    .stack_bytes = AHV_A32_STACK_BYTES,
  };

  /* No transition if a build accidentally exceeds its reserved RAM or
   * uses a framebuffer layout different from the measured display mode.
   */
  if (ahv_a32_payload_bytes == 0 ||
      ahv_a32_payload_bytes > AHV_A32_PAYLOAD_BYTES ||
      !ahv_fb_handoff_validate(&descriptor, AHV_A32_DESCRIPTOR_BASE))
    {
      a64_boottrace_status(-1);
      return;
    }

  /* The handoff has no return path.  Stop EL1 IRQ/FIQ preemption before
   * copying into the reserved region and publishing it to lower state.
   */
  __asm__ volatile("msr daifset, #0xf\n\tisb" ::: "memory");

  memcpy((void *)(uintptr_t)AHV_A32_PAYLOAD_BASE, ahv_a32_payload,
         ahv_a32_payload_bytes);
  memcpy((void *)(uintptr_t)AHV_A32_DESCRIPTOR_BASE, &descriptor,
         sizeof(descriptor));

  /* NuttX maps this DRAM cacheable.  The A32 probe enters with cache off,
   * and the display engine reads the framebuffer by DMA.
   */
  up_clean_dcache(AHV_A32_PAYLOAD_BASE,
                  AHV_A32_PAYLOAD_BASE + ahv_a32_payload_bytes);
  up_invalidate_icache(AHV_A32_PAYLOAD_BASE,
                       AHV_A32_PAYLOAD_BASE + ahv_a32_payload_bytes);
  up_clean_dcache(AHV_A32_DESCRIPTOR_BASE,
                  AHV_A32_DESCRIPTOR_BASE + sizeof(descriptor));
  up_clean_dcache(descriptor.framebuffer_base,
                  descriptor.framebuffer_base +
                      descriptor.framebuffer_allocation_bytes);
  up_clean_dcache_all();
  a64_boottrace_stage(73);
  ahv_el1_handoff_to_a32(AHV_A32_DESCRIPTOR_BASE);
}
