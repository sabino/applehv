"""Host checks for the non-mutating ARM user-undefined receipt."""
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/native/pinephone-xnu-compat/undef_probe.c"


class UndefProbeTests(unittest.TestCase):
    def test_user_swp_and_passthrough_classification(self):
        harness = r'''
#include "undef_probe.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static uint32_t instruction;
static unsigned copies;
static int copy_user(uint32_t address, void *dest, uint32_t length, void *ctx)
{
  (void)ctx;
  assert(address == 0x2fe25724u && length == 4);
  copies++;
  memcpy(dest, &instruction, 4);
  return 0;
}

int main(void)
{
  uint32_t saved[17] = {0};
  struct ahv_undef_receipt receipt;
  saved[0] = 0x11;
  saved[1] = 0x22;
  saved[2] = 0x33;
  saved[15] = 0x2fe25724u;
  saved[16] = 0x10;
  instruction = 0xe1002091u;
  assert(ahv_capture_user_undef(saved, 0x1234, copy_user, 0, &receipt) ==
         AHV_UNDEF_USER_ARM_SWP);
  assert(receipt.pc == saved[15] && receipt.cpsr == saved[16]);
  assert(receipt.opcode == instruction && receipt.thread == 0x1234);
  assert(receipt.r0 == 0x11 && receipt.r1 == 0x22 && receipt.r2 == 0x33);
  assert(copies == 1);
  instruction = 0xe1402091u; /* SWPB */
  assert(ahv_capture_user_undef(saved, 0, copy_user, 0, &receipt) ==
         AHV_UNDEF_USER_ARM_SWP);
  instruction = 0xe1a02091u;
  assert(ahv_capture_user_undef(saved, 0, copy_user, 0, &receipt) ==
         AHV_UNDEF_USER_ARM_OTHER);
  saved[16] = 0x13; /* privileged SVC */
  assert(ahv_capture_user_undef(saved, 0, copy_user, 0, &receipt) ==
         AHV_UNDEF_IGNORED);
  assert(copies == 3);
  saved[16] = 0x30; /* user Thumb */
  assert(ahv_capture_user_undef(saved, 0, copy_user, 0, &receipt) ==
         AHV_UNDEF_USER_THUMB);
  assert(copies == 3);
  saved[16] = 0x10;
  saved[15] = 0xc0063384u; /* kernel virtual address */
  assert(ahv_capture_user_undef(saved, 0, copy_user, 0, &receipt) ==
         AHV_UNDEF_IGNORED);
  assert(copies == 3);
  saved[15] = 0x2fe25725u; /* malformed ARM PC */
  assert(ahv_capture_user_undef(saved, 0, copy_user, 0, &receipt) ==
         AHV_UNDEF_USER_COPY_FAILED);
  assert(copies == 3);
  return 0;
}
'''
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            test = directory / "test.c"
            executable = directory / "test"
            test.write_text(harness)
            subprocess.run(["cc", "-std=c17", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=address,undefined", "-I", str(SOURCE.parent),
                            str(SOURCE), str(test), "-o", str(executable)], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
