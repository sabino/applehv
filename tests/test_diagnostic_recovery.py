"""Original diagnostic-only watchdog register tests; no hardware execution."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'platform/native/pinephone-xnu-usb'
TEST_HEADER='''#include <stdint.h>
int ahv_recovery_test_admit(void);
unsigned ahv_recovery_test_irq(unsigned);
uintptr_t ahv_recovery_test_page(void),ahv_recovery_test_state_page(void);
unsigned ahv_recovery_test_ready(void),ahv_recovery_test_expired(void),ahv_recovery_test_pets(void);
void ahv_recovery_test_expire(void),ahv_recovery_test_clear(void),ahv_recovery_test_barrier(void);
uint32_t ahv_recovery_test_read(uintptr_t,unsigned);
void ahv_recovery_test_write(uintptr_t,unsigned,uint32_t);
#define AHV_DIAG_RECOVERY_ADMIT() ahv_recovery_test_admit()
#define AHV_DIAG_RECOVERY_IRQ(v) ahv_recovery_test_irq(v)
#define AHV_DIAG_RECOVERY_PET_PAGE() ahv_recovery_test_page()
#define AHV_DIAG_RECOVERY_STATE_PAGE() ahv_recovery_test_state_page()
#define AHV_DIAG_RECOVERY_READY() ahv_recovery_test_ready()
#define AHV_DIAG_RECOVERY_EXPIRED() ahv_recovery_test_expired()
#define AHV_DIAG_RECOVERY_PETS() ahv_recovery_test_pets()
#define AHV_DIAG_RECOVERY_SET_EXPIRED() ahv_recovery_test_expire()
#define AHV_DIAG_RECOVERY_CLEAR_PET() ahv_recovery_test_clear()
#define AHV_DIAG_RECOVERY_BARRIER() ahv_recovery_test_barrier()
#define AHV_DIAG_RECOVERY_READ(p,r) ahv_recovery_test_read(p,r)
#define AHV_DIAG_RECOVERY_WRITE(p,r,v) ahv_recovery_test_write(p,r,v)
'''

class DiagnosticRecoveryTests(unittest.TestCase):
    def test_actual_c_single_shot_inhibit_before_arm_and_refusals(self):
        scenarios=['normal','admit-refuse','irq-masked','not-ready','state-mismatch','bad-page','no-page',
                   'cfg-conflict','short-reset','expire-refuse','clear-refuse','cfg-readback','mode-readback',
                   'pets-conflict','reentry','republish','already-expired']
        with tempfile.TemporaryDirectory(prefix='applehv-diagnostic-recovery-') as tmp:
            root=Path(tmp);(root/'recovery_abi.h').write_text(TEST_HEADER)
            for enabled in (None,0,1):
                binary=root/str(enabled);flags=[] if enabled is None else [f'-DAHV_USB_DIAGNOSTIC_RECOVERY={enabled}']
                subprocess.run([shutil.which('cc'),'-std=c17','-Wall','-Wextra','-Wpedantic','-Werror',
                    '-fsanitize=address,undefined','-fno-sanitize-recover=all',*flags,
                    '-I',str(root),'-I',str(SOURCE),str(ROOT/'tests/diagnostic_recovery_test.c'),
                    str(SOURCE/'diagnostic_recovery.c'),'-o',str(binary)],check=True,capture_output=True,text=True)
                for scenario in scenarios:
                    with self.subTest(enabled=enabled,scenario=scenario):
                        run=subprocess.run([str(binary),scenario],capture_output=True,text=True,timeout=5,
                            env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
                        self.assertEqual(run.returncode,0,run.stderr)
                        self.assertEqual(run.stdout.strip(),'SYNTHETIC_DIAGNOSTIC_RECOVERY_PASS')

    def test_disabled_arm_objects_identical_and_flag_rejected(self):
        with tempfile.TemporaryDirectory(prefix='applehv-diagnostic-recovery-off-') as tmp:
            root=Path(tmp);objects=[]
            flags=['--target=armv8a-none-eabi','-mcpu=cortex-a53','-marm','-mfloat-abi=soft',
                   '-ffixed-r9','-ffreestanding','-fno-builtin','-fno-pic','-fno-stack-protector','-Os']
            for enabled in (None,0,2):
                output=root/str(enabled);extra=[] if enabled is None else [f'-DAHV_USB_DIAGNOSTIC_RECOVERY={enabled}']
                done=subprocess.run(['clang',*flags,*extra,'-I',str(SOURCE),'-c',str(SOURCE/'diagnostic_recovery.c'),
                                     '-o',str(output)],capture_output=True,text=True)
                self.assertEqual(done.returncode==0,enabled!=2,done.stderr)
                if enabled==2:self.assertIn('must be absent, zero or one',done.stderr)
                else:objects.append(output.read_bytes())
            self.assertEqual(objects[0],objects[1])

if __name__=='__main__':unittest.main()
