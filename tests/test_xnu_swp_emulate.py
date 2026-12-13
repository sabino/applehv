"""Synthetic AArch32 SWP/SWPB exception-state checks; no Apple code runs."""
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/native/pinephone-xnu-compat"


class SwpEmulateTests(unittest.TestCase):
    def test_user_swp_semantics_and_fallback(self):
        harness = r'''
#include "swp_emulate.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static uint32_t instruction;
static uint8_t memory[16];
static unsigned exchanges;
static unsigned reads;
static int deny;
static uint32_t expected_pc;

static int read_instruction(uint32_t address, void *dest, uint32_t length,
                            void *ctx)
{
  (void)ctx;
  assert(address == expected_pc && length == 4);
  reads++;
  memcpy(dest, &instruction, 4);
  return 0;
}

static int exchange(uint32_t address, uint32_t value, unsigned width,
                    uint32_t *old, void *ctx)
{
  (void)ctx;
  exchanges++;
  if (deny || address < 0x1000 || address + width > 0x1010)
    return -1;
  assert(width == 1 || (width == 4 && !(address & 3)));
  *old = 0;
  memcpy(old, memory + address - 0x1000, width);
  memcpy(memory + address - 0x1000, &value, width);
  return 0;
}

static uint32_t encode(unsigned cond, unsigned byte, unsigned rn,
                       unsigned rd, unsigned rm)
{
  return (cond << 28) | 0x01000090u | (byte << 22) | (rn << 16) |
         (rd << 12) | rm;
}

static void init(uint32_t saved[17], uint32_t pc)
{
  memset(saved, 0, 17 * 4);
  expected_pc = pc;
  saved[15] = pc;
  saved[16] = 0x10;
  exchanges = reads = deny = 0;
}

int main(void)
{
  uint32_t saved[17], prior[17];
  struct ahv_swp_receipt receipt;
  uint32_t value;

  init(saved, 0x2fe25724);
  instruction = encode(14, 0, 0, 2, 1); /* observed dyld form */
  saved[0] = 0x1000; saved[1] = 1; saved[2] = 0xffffffffu;
  value = 0x12345678;
  memcpy(memory, &value, 4);
  assert(ahv_try_emulate_user_swp(saved, 7, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_EMULATED);
  assert(saved[2] == value && saved[15] == 0x2fe25728);
  memcpy(&value, memory, 4);
  assert(value == 1 && receipt.address == 0x1000 && receipt.width == 4);
  assert(exchanges == 1 && reads == 1);

  /* A different PC and overlapping Rn/Rd/Rm must use the old registers. */
  init(saved, 0x20001000);
  instruction = encode(14, 0, 7, 7, 7);
  saved[7] = 0x1004; value = 0xcafebabe;
  memcpy(memory + 4, &value, 4);
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_EMULATED);
  assert(saved[7] == 0xcafebabe && saved[15] == 0x20001004);
  memcpy(&value, memory + 4, 4);
  assert(value == 0x1004);

  init(saved, 0x10002000);
  instruction = encode(14, 1, 4, 5, 6);
  saved[4] = 0x1003; saved[5] = 0xffffffffu; saved[6] = 0x1234ab;
  memory[3] = 0x57;
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_EMULATED);
  assert(saved[5] == 0x57 && memory[3] == 0xab && receipt.width == 1);

  /* Conditions use saved NZCV; a false condition advances without memory. */
  init(saved, 0x10003000);
  instruction = encode(0, 0, 0, 1, 2); /* EQ, Z clear */
  saved[0] = 0x1000;
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_CONDITION_FALSE);
  assert(saved[15] == 0x10003004 && exchanges == 0);
  init(saved, 0x10003010);
  instruction = encode(8, 0, 0, 1, 2); /* HI: C set, Z clear */
  saved[16] |= 1u << 29;
  saved[0] = 0x1000;
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_EMULATED);

  /* Exercise every conditional encoding with one passing and one failing
   * saved NZCV state. AL has no failing state. */
  {
    const uint32_t pass[14] = {
      1u << 30, 0, 1u << 29, 0, 1u << 31, 0, 1u << 28, 0,
      1u << 29, 0, 0, 1u << 31, 0, 1u << 30
    };
    const uint32_t fail[14] = {
      0, 1u << 30, 0, 1u << 29, 0, 1u << 31, 0, 1u << 28,
      1u << 30, 1u << 29, 1u << 31, 0, 1u << 30, 0
    };
    for (unsigned cond = 0; cond < 14; ++cond) {
      init(saved, 0x10003100 + 8 * cond);
      instruction = encode(cond, 0, 0, 1, 2);
      saved[0] = 0x1000; saved[2] = cond + 1;
      saved[16] |= pass[cond];
      assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                      &receipt) == AHV_SWP_EMULATED);
      init(saved, 0x10003104 + 8 * cond);
      saved[0] = 0x1000; saved[2] = cond + 1;
      saved[16] |= fail[cond];
      assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                      &receipt) == AHV_SWP_CONDITION_FALSE);
      assert(exchanges == 0);
    }
  }

  /* Read-only/COW/unmapped backends must refuse without register changes. */
  init(saved, 0x10004000);
  instruction = encode(14, 0, 0, 1, 2);
  saved[0] = 0x1000; saved[1] = 0xaa; saved[2] = 0xbb;
  memcpy(prior, saved, sizeof(saved)); deny = 1;
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_MEMORY_FAULT);
  assert(!memcmp(prior, saved, sizeof(saved)));
  deny = 0; saved[0] = 0x1001;
  memcpy(prior, saved, sizeof(saved));
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_MEMORY_FAULT);
  assert(!memcmp(prior, saved, sizeof(saved)));
  saved[0] = 0xc0001000u;
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_MEMORY_FAULT);

  /* VFP, Thumb, kernel, reserved condition and PC operands pass through. */
  init(saved, 0x2fe08004);
  instruction = 0xed2d8b11u;
  memcpy(prior, saved, sizeof(saved));
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_UNRELATED);
  assert(!memcmp(prior, saved, sizeof(saved)) && exchanges == 0);
  saved[16] = 0x30;
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_UNRELATED);
  saved[16] = 0x13;
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_UNRELATED);
  saved[16] = 0x10;
  instruction = encode(15, 0, 0, 1, 2);
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_UNPREDICTABLE);
  instruction = encode(14, 0, 15, 1, 2);
  assert(ahv_try_emulate_user_swp(saved, 0, read_instruction, exchange, 0,
                                  &receipt) == AHV_SWP_UNPREDICTABLE);
  assert(exchanges == 0);
  return 0;
}
'''
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            source = directory / "test.c"
            executable = directory / "test"
            source.write_text(harness)
            subprocess.run(["cc", "-std=c17", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=address,undefined", "-I", str(SOURCE),
                            str(SOURCE / "undef_probe.c"),
                            str(SOURCE / "swp_emulate.c"), str(source),
                            "-o", str(executable)], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
