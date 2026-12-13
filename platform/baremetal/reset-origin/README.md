# Original EL2 reset-origin probe

Run `python3 scripts/run_reset_origin_probe.py --out work/<new-directory>`
from the repository root. It requires Clang/LLD, the LLVM object tools, QEMU
with `virt-11.1` and Cortex-A53 TCG, and an AArch64-capable GDB with Python.
The output directory must be new. A private local UNIX debugger socket is
used; the machine has one CPU, no attached disk and no network interface.

The fixture links the unchanged production `psci_reset_vector.S` into its
own nonempty section, bounded by the real 112-byte slot. Its original secure
EL3 entry enters EL2, writes the synthetic ESR_EL2/SPSR_EL2/request inputs,
reads them back, and branches to the compiled production handler. The
debugger single-steps at most 128 instructions per case and checks the loaded
handler hash before and after. QEMU, debugger and subprocess waits are bounded.

The 36 cases comprise 14 accepts and 22 rejects. Accepts cover ARM and Thumb
SVC status, flags, each ISS bit 16 through 24, and all nine reserved bits
together with both instruction states. Rejects cover A32 usr/sys/IRQ/FIQ/
ABT/UND/MON/HYP and A64 EL0t/EL1t/EL1h/EL2h modes, other exception classes,
wrong IL/immediates, and wrong request words. Readbacks must match the exact
inputs, so a reserved-bit test cannot pass by having QEMU clear those bits.

Accepted cases must execute exactly one production SMC, reach the lower-A64
EL3 synchronous vector and record SMC32 `SYSTEM_RESET` (`0x84000009`) with
the expected exception syndrome, return address and originating EL2 mode.
The synthetic EL3 sink parks without returning. Rejected cases must reach
the production rejection park with no SMC or watchdog-store instruction in
the captured path, no sink record and no unexpected exception. The debugger
stops before any production watchdog store if one is unexpectedly reached.
This is instruction control-flow evidence; no watchdog model is added.

Each case retains the full PC trace, register-input readbacks, sink records,
runtime code hashes and tool output. The aggregate report records source
hashes, compiled bytes, commands and every expected/observed outcome.
`tests/test_reset_origin_probe.py` checks evidence rejection, exact linked
production bytes and a failing slot-overflow control.

The test executes only original code in QEMU. It validates the compiled
qualifier for supplied exception state. It does not test real A32 HVC vector
routing, platform firmware reset, watchdog behavior, physical execution or
any Apple guest. Those require separate integration evidence.
