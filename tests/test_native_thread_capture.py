"""Original captured-main sampler with synthetic ownership/stop/fault paths."""
from pathlib import Path
import os,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'platform/native/pinephone-xnu-usb'
HEADER=r'''
int fake_safe(void);void *fake_current(void);void *fake_process(void);
unsigned fake_pid(void *);unsigned fake_version(void *);unsigned fake_exiting(void *);
const char *fake_name(void *);void fake_reference(void *);void fake_deallocate(void *);
void *fake_task(void *);void fake_task_ref(void *);void fake_task_drop(void *);
void *fake_map(void *);void *fake_task_process(void *);
void fake_map_ref(void *);void fake_map_drop(void *);
int fake_suspend(void *);int fake_resume(void *);
int fake_state(void *,int,uint32_t *,uint32_t *);
int fake_read(void *,uint32_t,void *,uint32_t);
#define AHV_THREAD_MAIN_CALLER_PC 0xb448u
#define AHV_THREAD_SAFE_CONTEXT fake_safe
#define AHV_THREAD_CURRENT fake_current
#define AHV_THREAD_CURRENT_PROCESS fake_process
#define AHV_THREAD_PROCESS_PID fake_pid
#define AHV_THREAD_PROCESS_VERSION fake_version
#define AHV_THREAD_PROCESS_EXITING fake_exiting
#define AHV_THREAD_PROCESS_NAME fake_name
#define AHV_THREAD_REFERENCE fake_reference
#define AHV_THREAD_DEALLOCATE fake_deallocate
#define AHV_THREAD_TASK fake_task
#define AHV_THREAD_TASK_REFERENCE fake_task_ref
#define AHV_THREAD_TASK_DEALLOCATE fake_task_drop
#define AHV_THREAD_TASK_MAP fake_map
#define AHV_THREAD_TASK_PROCESS fake_task_process
#define AHV_THREAD_MAP_REFERENCE fake_map_ref
#define AHV_THREAD_MAP_DEALLOCATE fake_map_drop
#define AHV_THREAD_SUSPEND fake_suspend
#define AHV_THREAD_RESUME fake_resume
#define AHV_THREAD_GET_STATE fake_state
#define AHV_THREAD_MAP_READ fake_read
'''
class NativeThreadCaptureTests(unittest.TestCase):
 def test_actual_sampler_balances_ownership_and_resumes_all_successful_stops(self):
  with tempfile.TemporaryDirectory(prefix='ahv-main-thread-') as tmp:
   p=Path(tmp);(p/'thread_abi.h').write_text(HEADER);binary=p/'fixture'
   subprocess.run(['cc','-std=c17','-Wall','-Wextra','-Werror','-DAHV_USB_RECEIVE_CAPTURE=1','-fsanitize=address,undefined','-fno-sanitize-recover=all','-I',str(p),'-I',str(SOURCE),str(SOURCE/'native_thread_capture.c'),str(ROOT/'tests/native_thread_capture_test.c'),'-o',str(binary)],check=True,capture_output=True,text=True)
   cases=('usb-normal','usb-resume-error','usb-released','normal','caller','reason','copy-error','pid','query-version','process-version','unsafe','name','wrong-current','no-task','no-map','row-version','exiting','task-process','self-sample','suspend-error','state-error','resume-error','read-error','short-state','bad-mode','bad-endian','bad-pc','bad-sp','bad-fp','reverse','outside','bad-return','cap','nested','release-before','dual-normal','dual-conflict','dual-nested','dual-resume-error','cc-only','cc-name','cc-pid','cc-version','cc-process','cc-current','cc-restart','cc-release-before')
   for case in cases:
    with self.subTest(case=case):
     r=subprocess.run([str(binary),case],capture_output=True,text=True,timeout=15,env=dict(os.environ,ASAN_OPTIONS='detect_leaks=0'))
     self.assertEqual(r.returncode,0,r.stderr);self.assertEqual(r.stdout.strip(),'SYNTHETIC_NATIVE_MAIN_THREAD_PASS')
