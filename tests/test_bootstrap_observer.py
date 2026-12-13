"""Original bounded bootstrap observation fixtures; no services or firmware execution."""
from pathlib import Path
import os,subprocess,tempfile,unittest
R=Path(__file__).resolve().parents[1];S=R/'platform/native/pinephone-xnu-usb'
ABI='''#include <stdint.h>
unsigned fake_irq(unsigned),fake_pid(void *),fake_version(void *);
int fake_context(void),fake_copy(uint32_t,void *,uint32_t),fake_trap(void *),fake_put(uint32_t,void *,uint32_t);
void *fake_proc(void),*fake_thread(void);
const char *fake_name(void *);
void fake_reference(void *),fake_release(void *),fake_capture(void *,void *,unsigned,unsigned);
uint64_t fake_tick(void);
#define AHV_BOOTSTRAP_IRQ(v) fake_irq(v)
#define AHV_BOOTSTRAP_CONTEXT() fake_context()
#define AHV_BOOTSTRAP_CURRENT_PROCESS() fake_proc()
#define AHV_BOOTSTRAP_CURRENT_THREAD() fake_thread()
#define AHV_BOOTSTRAP_PID(p) fake_pid(p)
#define AHV_BOOTSTRAP_VERSION(p) fake_version(p)
#define AHV_BOOTSTRAP_NAME(p) fake_name(p)
#define AHV_BOOTSTRAP_THREAD_REFERENCE(t) fake_reference(t)
#define AHV_BOOTSTRAP_THREAD_RELEASE(t) fake_release(t)
#define AHV_BOOTSTRAP_CAPTURE_MAIN(p,t,id,v) fake_capture(p,t,id,v)
#define AHV_BOOTSTRAP_COPYIN(u,b,n) fake_copy(u,b,n)
#define AHV_BOOTSTRAP_REAL_TRAP(a) fake_trap(a)
#define AHV_BOOTSTRAP_REAL_PUT(u,k,n) fake_put(u,k,n)
#define AHV_BOOTSTRAP_TICK() fake_tick()
'''
class BootstrapObserverTests(unittest.TestCase):
 def test_actual_c_continuation_replies_once_forwarding_and_owned_refs(self):
  scenarios=['success','continuation','inline','remote-error','zero-error','wrong-reply-port','bad-descriptor','send-once','trap-failure','put-failure','request-copy-fault','reply-copy-fault','wrong-process','wrong-context','wrong-id','wrong-service','wrong-receive','timed','freeze-pending','late-put','wrong-thread','version-change','overflow','freeze-during-copy','freeze-during-trap']
  with tempfile.TemporaryDirectory(prefix='applehv-bootstrap-') as d:
   p=Path(d);(p/'bootstrap_abi.h').write_text(ABI)
   for flag in (None,0,1):
    extra=[] if flag is None else [f'-DAHV_USB_BOOTSTRAP_OBSERVER={flag}']
    binary=p/str(flag)
    c=subprocess.run(['cc','-std=c17','-Wall','-Wextra','-Wpedantic','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all',*extra,'-I',str(p),'-I',str(S),str(R/'tests/bootstrap_observer_test.c'),str(S/'native_bootstrap_observer.c'),'-o',str(binary)],capture_output=True,text=True)
    self.assertEqual(c.returncode,0,c.stderr)
    for scenario in scenarios:
     with self.subTest(flag=flag,scenario=scenario):
      x=subprocess.run([str(binary),scenario],capture_output=True,text=True,timeout=5,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
      self.assertEqual(x.returncode,0,x.stderr);self.assertEqual(x.stdout.strip(),'SYNTHETIC_BOOTSTRAP_OBSERVER_PASS')
 def test_default_off_arm_objects_identical_and_unknown_flag_rejected(self):
  with tempfile.TemporaryDirectory(prefix='applehv-bootstrap-off-') as d:
   p=Path(d);(p/'bootstrap_abi.h').write_text(ABI);objects=[]
   for flag in (None,0,2):
    extra=[] if flag is None else [f'-DAHV_USB_BOOTSTRAP_OBSERVER={flag}']
    o=p/str(flag)
    x=subprocess.run(['clang','--target=armv8a-none-eabi','-mcpu=cortex-a53','-mthumb','-mfloat-abi=soft','-mfpu=none','-ffixed-r9','-ffreestanding','-fno-builtin','-fno-pic','-fno-stack-protector','-Os',*extra,'-I',str(p),'-I',str(S),'-c',str(S/'native_bootstrap_observer.c'),'-o',str(o)],capture_output=True,text=True)
    self.assertEqual(x.returncode==0,flag!=2,x.stderr)
    if flag!=2:objects.append(o.read_bytes())
    else:self.assertIn('must be absent, zero or one',x.stderr)
   self.assertEqual(objects[0],objects[1])
if __name__=='__main__':unittest.main()
