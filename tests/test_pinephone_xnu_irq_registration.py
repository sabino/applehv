"""Host ABI mock for the A53 XNU IRQ registration boundary."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-a53-timer/irq-registration.c'
INCLUDE = SOURCE.parent

HARNESS = r'''
#include "irq-registration.h"
#include <assert.h>
#include <stdint.h>

static uint32_t cpu_data[0xb8 / 4];
static unsigned installer_calls;
static unsigned enable_side_effects;
static unsigned screen_side_effects;
static int corrupt_install;
static uintptr_t seen_cpu, seen_controller, seen_callback, seen_arg;
static uint32_t seen_index;

static void original_installer(uintptr_t cpu, uint32_t index,
                               uintptr_t controller, uintptr_t callback,
                               uintptr_t arg)
{
    installer_calls++;
    seen_cpu = cpu;
    seen_index = index;
    seen_controller = controller;
    seen_callback = callback;
    seen_arg = arg;
    /* Model the measured 4A102 _ml_install_interrupt_handler effects. */
    cpu_data[0xa8 / 4] = (uint32_t)cpu;
    cpu_data[0xac / 4] = index;
    cpu_data[0xb0 / 4] = (uint32_t)controller;
    cpu_data[0xa4 / 4] = (uint32_t)(corrupt_install ? 0xdead : callback);
    cpu_data[0xb4 / 4] = (uint32_t)arg;
    cpu_data[0x1c / 4] = 1;
    enable_side_effects++;
    screen_side_effects++;
}

int main(void)
{
    a53_xnu_irq_request request = {
        .cpu_object = 0x1100, .cpu_index = 0,
        .controller = 0x2200, .callback = 0x3300, .callback_arg = 0
    };
    a53_xnu_native_irq native = {
        .cpu_data = cpu_data, .gicc = 0x4400, .gicd = 0x5500,
        .sgi_callback = 0x6600
    };
    a53_xnu_irq_registration state;
    a53_xnu_irq_registration_init(&state);

    /* Unsupported CPU and invalid map cannot call the original installer. */
    request.cpu_index = 1;
    assert(a53_xnu_irq_registration_apply(&state, &request, &native,
           original_installer) == A53_XNU_IRQ_UNSUPPORTED_CPU);
    assert(installer_calls == 0 && state.requested.cpu_index == 1);
    request.cpu_index = 0;
    native.gicc = 0;
    assert(a53_xnu_irq_registration_apply(&state, &request, &native,
           original_installer) == A53_XNU_IRQ_INVALID_ARGUMENT);
    assert(installer_calls == 0);
    native.gicc = 0x4400;

    assert(a53_xnu_irq_registration_apply(&state, &request, &native,
           original_installer) == A53_XNU_IRQ_OK);
    assert(state.installed == 1 && state.attempted == 1);
    assert(installer_calls == 1 && enable_side_effects == 1 &&
           screen_side_effects == 1);
    assert(seen_cpu == request.cpu_object && seen_index == 0);
    assert(seen_controller == native.gicc && seen_callback == native.sgi_callback);
    assert(seen_arg == native.gicd && seen_callback != request.callback);
    assert(cpu_data[0xa4 / 4] == native.sgi_callback);
    assert(cpu_data[0xb0 / 4] == native.gicc);
    assert(cpu_data[0xb4 / 4] == native.gicd);
    assert(state.requested.cpu_object == request.cpu_object);
    assert(state.requested.controller == request.controller);
    assert(state.requested.callback == request.callback);
    assert(state.requested.callback_arg == request.callback_arg);
    assert(a53_xnu_irq_registration_apply(&state, &request, &native,
           original_installer) == A53_XNU_IRQ_ALREADY_ATTEMPTED);
    assert(installer_calls == 1);

    /* A wrong installed callback remains a diagnostic failure, not success. */
    a53_xnu_irq_registration_init(&state);
    corrupt_install = 1;
    assert(a53_xnu_irq_registration_apply(&state, &request, &native,
           original_installer) == A53_XNU_IRQ_INSTALL_MISMATCH);
    assert(state.attempted == 1 && state.installed == 0);
    assert(installer_calls == 2 && state.requested.callback == 0x3300);
    return 0;
}
'''


class PinephoneXnuIrqRegistrationTest(unittest.TestCase):
    def test_original_installer_substitution_and_failure_paths(self):
        compiler = shutil.which('cc')
        if not compiler:
            self.skipTest('A host C compiler is unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            harness = directory / 'irq-registration-test.c'
            executable = directory / 'irq-registration-test'
            harness.write_text(HARNESS)
            subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-pedantic', '-I', str(INCLUDE), str(SOURCE),
                            str(harness), '-o', str(executable)], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == '__main__':
    unittest.main()
