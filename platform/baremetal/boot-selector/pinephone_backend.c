/* SPDX-License-Identifier: MIT */
/* Physical PinePhone backend for the original AppleHV boot-selector core.
 * This file is copied into the pinned Apache NuttX checkout for private
 * builds; it does not change the license of NuttX itself. */

#include <nuttx/config.h>
#include <nuttx/cache.h>
#include <inttypes.h>
#include <stdint.h>
#include <syslog.h>

#include "a64_boottrace.h"
#include "a64_de.h"
#include "a64_rsb.h"
#include "arm64_internal.h"
#include "pinephone_display.h"
#include "run.h"

#define AXP803_RT_ADDRESS 0x2du
#define AXP803_PEK_STATUS 0x4cu
#define PEK_RELEVANT 0x78u
#define PEK_FALL 0x20u
#define PEK_SHORT 0x10u

#define LRADC_BASE 0x01c21800u
#define LRADC_CTRL 0x00u
#define LRADC_INTC 0x04u
#define LRADC_INTS 0x08u
#define LRADC_DATA0 0x0cu
#define LRADC_KEYDOWN 0x02u
#define LRADC_KEYUP 0x10u

#define WDOG_CTRL 0x01c20cb0u
#define WDOG_CFG 0x01c20cb4u
#define WDOG_MODE 0x01c20cb8u
#define WDOG_RELOAD 0x14afu
#define WDOG_RECOVERY_MODE 0xb1u
#define WDOG_RESET_MODE 0x11u

/* RTC GP_DATA_REG0 survives the whole-system watchdog reset that reloads
 * SPL.  SRAM 0x10000..0x17fff cannot carry this record because SPL itself
 * occupies that range on the reviewed PinePhone U-Boot build. */
#define SELECTION_ADDRESS 0x01f00100u
#define SELECTION_MAGIC 0xa5u
#define SELECTION_TAIL 0x5au

typedef struct
{
  uint32_t *pixels;
  size_t pixels_words;
} AhvPhysicalMenu;

static inline volatile uint32_t *reg32(uintptr_t address)
{
  return (volatile uint32_t *)address;
}

static void barrier(void)
{
  __asm__ volatile("dsb sy\n\tisb" ::: "memory");
}

static uint64_t selector_now_ms(void *context)
{
  uint64_t counter;
  uint64_t frequency;
  (void)context;
  __asm__ volatile("mrs %0, cntpct_el0" : "=r"(counter));
  __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
  if (frequency == 0)
    {
      return 0;
    }

  return (counter / frequency) * 1000u +
         ((counter % frequency) * 1000u) / frequency;
}

static AhvMenuEvent selector_poll_event(void *context)
{
  volatile uint32_t *lradc = reg32(LRADC_BASE);
  uint32_t status;
  int pek;
  (void)context;

  pek = a64_rsb_read(AXP803_RT_ADDRESS, AXP803_PEK_STATUS);
  if (pek >= 0 && (pek & PEK_RELEVANT) != 0)
    {
      uint8_t relevant = (uint8_t)pek & PEK_RELEVANT;
      if (a64_rsb_write(AXP803_RT_ADDRESS, AXP803_PEK_STATUS,
                        relevant) < 0)
        {
          return AHV_MENU_RECOVERY;
        }
      if ((relevant & (PEK_FALL | PEK_SHORT)) != 0)
        {
          return AHV_MENU_CONFIRM;
        }
    }

  status = lradc[LRADC_INTS / 4u] & (LRADC_KEYDOWN | LRADC_KEYUP);
  if (status != 0)
    {
      uint32_t sample = lradc[LRADC_DATA0 / 4u] & 0x3fu;
      lradc[LRADC_INTS / 4u] = status;
      barrier();
      if ((status & LRADC_KEYDOWN) != 0)
        {
          if (sample >= 3u && sample <= 9u)
            {
              return AHV_MENU_UP;
            }
          if (sample >= 10u && sample <= 17u)
            {
              return AHV_MENU_DOWN;
            }
        }
    }

  return AHV_MENU_TICK;
}

static uint32_t selector_frame[AHV_MENU_WIDTH * AHV_MENU_HEIGHT]
  __attribute__((aligned(64)));

static int selector_publish(void *context, const AhvMenuDamage *damage)
{
  AhvPhysicalMenu *menu = context;
  if (!ahv_menu_copy_damage(menu->pixels, menu->pixels_words, selector_frame,
                            AHV_MENU_WIDTH * AHV_MENU_HEIGHT, AHV_MENU_WIDTH,
                            damage))
    {
      return 0;
    }

  for (unsigned n = 0; n < damage->count; ++n)
    {
      const AhvMenuRect *r = &damage->rects[n];
      uintptr_t start = (uintptr_t)(menu->pixels + r->y * AHV_MENU_WIDTH + r->x);
      uintptr_t end = start + ((r->height - 1) * AHV_MENU_WIDTH + r->width) *
                              sizeof(uint32_t);
      up_clean_dcache(start, end);
    }
  barrier();
  *reg32(WDOG_CTRL) = WDOG_RELOAD;
  barrier();
  return 1;
}

static void selector_wait_ms(void *context, uint32_t milliseconds)
{
  (void)context;
  /* Paused/unchanged ticks do not publish. Keep recovery alive independently. */
  *reg32(WDOG_CTRL) = WDOG_RELOAD;
  barrier();
  up_mdelay(milliseconds);
}

static int selection_code_valid(uint32_t choice)
{
  return choice == '3' || choice == 'M' || choice == 'N' || choice == 'R';
}

static void __attribute__((noreturn)) selector_record_and_reset(uint32_t choice)
{
  volatile uint32_t *record = reg32(SELECTION_ADDRESS);
  uint32_t code = selection_code_valid(choice) ? choice : 'R';
  uint32_t value = SELECTION_MAGIC | (code << 8) |
                   (((~code) & 0xffu) << 16) | (SELECTION_TAIL << 24);

  syslog(LOG_INFO, "AppleHV selector: choice=%c record=%08" PRIx32 "\n",
         (int)code, value);
  a64_boottrace_stage(92);
  a64_boottrace_status((int)code);
  *record = 0;
  barrier();
  *record = value;
  barrier();
  *reg32(WDOG_CFG) = 1;
  *reg32(WDOG_MODE) = WDOG_RESET_MODE;
  *reg32(WDOG_CTRL) = WDOG_RELOAD;
  barrier();
  for (;;)
    {
      __asm__ volatile("wfi");
    }
}

void __attribute__((noreturn)) ahv_boot_selector_start(void)
{
  static const AhvMenuEntry entries[] =
  {
    { '3', "iPhone OS 3.1.3", "7E18 - PinePhone", {3, 1, 3}, 3, 1, 0 },
    { 'M', "iPhone OS 1.1.4", "4A102 - iPhone1.1", {1, 1, 4}, 2, 1, 0 },
    { 'N', "iPod OS 1.1.4", "4A102 - N45", {1, 1, 4}, 1, 1, 0 },
    { 'R', "Jumpdrive", "Recovery and USB", {0, 0, 0}, 0, 1, 1 },
  };
  AhvPhysicalMenu physical =
  {
    .pixels = pinephone_display_base_buffer(),
    .pixels_words = pinephone_display_base_buffer_bytes() / sizeof(uint32_t),
  };
  AhvMenuBackend backend =
  {
    .context = &physical,
    .pixels = selector_frame,
    .capacity_words = AHV_MENU_WIDTH * AHV_MENU_HEIGHT,
    .stride_words = 720,
    .now_ms = selector_now_ms,
    .poll_event = selector_poll_event,
    .publish = selector_publish,
    .wait_ms = selector_wait_ms,
  };
  volatile uint32_t *lradc = reg32(LRADC_BASE);
  int pek;

  /* The pinned board demo leaves a circle and a square on UI channels 2/3.
   * Keep its initialized base scanout, disable those layers and commit the
   * single-pipe blender route before publishing our first complete frame. */
  if (a64_de_ui_channel_init(2, NULL, 0, 0, 0, 0, 0) < 0 ||
      a64_de_ui_channel_init(3, NULL, 0, 0, 0, 0, 0) < 0 ||
      a64_de_enable(1) < 0)
    {
      syslog(LOG_ERR, "PinePhone iOS selector: overlay cleanup failed\n");
      selector_record_and_reset('R');
    }
  syslog(LOG_INFO, "PinePhone iOS selector: base layer only\n");
  syslog(LOG_INFO, "AppleHV selector: visible menu start\n");
  a64_boottrace_stage(91);

  /* Discard boot-key residue before input becomes authoritative. */
  pek = a64_rsb_read(AXP803_RT_ADDRESS, AXP803_PEK_STATUS);
  if (pek >= 0 && (pek & PEK_RELEVANT) != 0)
    {
      (void)a64_rsb_write(AXP803_RT_ADDRESS, AXP803_PEK_STATUS,
                          (uint8_t)pek & PEK_RELEVANT);
    }
  lradc[LRADC_INTC / 4u] = 0;
  lradc[LRADC_INTS / 4u] = LRADC_KEYDOWN | LRADC_KEYUP;
  lradc[LRADC_CTRL / 4u] = 0x02000141u;
  *reg32(WDOG_CFG) = 1;
  *reg32(WDOG_MODE) = WDOG_RECOVERY_MODE;
  *reg32(WDOG_CTRL) = WDOG_RELOAD;
  barrier();

  selector_record_and_reset(ahv_menu_run(entries,
      sizeof(entries) / sizeof(entries[0]), &backend));
}
