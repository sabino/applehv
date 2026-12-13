# 23. Executed AArch32 initialization tests

Date: 23 September 2026. AHV-019 / N0. **Original diagnostic boots locally in QEMU TCG. No Apple kernel or PinePhone execution.**

## Reproduce

Requires Clang, LLD, llvm-objcopy and QEMU with the `virt-11.1` machine and `cortex-a53` CPU model. The local versions were Clang/LLD 22.1.8 and QEMU 11.1.1. LLD and the AArch64 QEMU package were installed through the authorized Omarchy package workflow.

```sh
python3 scripts/run_cpu_tests.py --out work/cpu-test-001
```

Choose a new output directory for each experiment. The command builds and runs two original payloads, captures serial/error output, records source and binary hashes plus exact commands, and exits successfully only when the normal test and unexpected-fault control pass. Each payload parks after reporting; the runner terminates it after three seconds. A timeout alone is never success. No storage or network device is attached.

For the visible hello-world demo, run `bash scripts/demo_cpu.sh`. It streams QEMU serial output live, then waits for Enter to boot again or `q` + Enter to close. Each boot creates a new evidence directory automatically. The second run deliberately aborts to check error handling; its zero-valued unfinished fields are expected. The equivalent single-run option is `python3 scripts/run_cpu_tests.py --live --out work/cpu-live-001`.

This is an executable CPU checkpoint for the native-port investigation. The EL2 launcher enters an original AArch32 supervisor payload with stage 2 disabled, then receives a terminal HVC report. It does not provide an operating-system hypervisor, Samsung peripherals, or an Apple boot environment. All addresses and the fixed PL011 UART belong to the pinned **QEMU virt** test layout; this ELF is not a PinePhone image. QEMU documents `virt` as a synthetic board. [S10]

## Results

| Test | Observed result |
| --- | --- |
| AArch64 entry | EL2; `ID_AA64PFR0_EL1=0x222` |
| AArch32 supervisor entry | CPSR `0x1d3`: ARM state, SVC mode, asynchronous abort/IRQ/FIQ masked |
| ARM/Thumb interworking | Thumb SVC saved CPSR `0x600001f3`; exception return and branch back to ARM complete |
| Deliberate undefined instruction | Exactly one known UDF handled in UND mode, saved SVC state restored |
| Stage-1 translation | Short descriptors, `TTBCR.N=2`, domain 0 client; high alias returns the word written through its physical identity mapping |
| Deliberate unmapped access | `DFSR=5`, `DFAR=0x60000000`; ABT handler returns to the instruction after the known fault |
| Controlled return to EL2 | Lower-AArch32 synchronous vector `0x600`, `ESR_EL2=0x4a000053`, expected return PC, `HCR_EL2=0` |
| Device-mapped UART / hello world | AArch32 writes its greeting via virtual `0xf0900000`, translated to PL011 at physical `0x09000000`, with the MMU on |
| Legacy PPMR read | ARM1176 CP15 tuple raises Undefined on this A53 model; destination retains the sentinel, not an emulated register value |
| Unexpected-fault control | A second payload faults at an unapproved UDF address and stops with failure recorded; it never reports the normal success marker |

Seven normal checks plus the negative control passed in the hello-world extension. The runner also requires the actual guest greeting and recorded PPMR outcome; a different outcome on another model/version requires review. Seven offline tests check evidence acceptance, missing checks, contradictory results, greeting presence and no-overwrite behavior.

The first run exposed a diagnostic mistake: reading CPSR directly did not expose the Thumb T bit. The corrected test takes an exception from Thumb and inspects saved CPSR instead. The unsuccessful record is retained, alongside successful runs, under private `work/native-cpu-001/`. This was a test-observation correction, not an Apple kernel change.

## Test memory layout

| QEMU physical address | Reservation |
| --- | --- |
| `0x40080000` | AArch64 launcher, vectors and stack; linker prevents overlap with A32 code |
| `0x40200000` | Original AArch32 code and vectors; linker prevents overlap with report |
| `0x40300000` | 96-byte result record |
| `0x40310000` | Initial SVC stack top; exception handlers use registers only |
| `0x40400000` | 16 KiB first-level translation table |
| `0x40500000` | Test word; aliased at virtual `0xc0500000` |
| `0x60000000` | Deliberately unmapped address |
| `0x09000000` | PL011 peripheral; new Device section at virtual `0xf0900000` |

The RAM mappings cover `0x40000000..0x40ffffff` and one alias section. A separate Device section maps the UART. Instruction/data caches stay disabled. No timing, coherency or cache-maintenance equivalence is established. The table uses ordinary 1 MiB sections; the kernel's supersection/high-vector mappings still need separate tests. The greeting is written from AArch32 EL1 with its MMU on; launcher/results UART output occurs in EL2 with its MMU off. There is no GIC/timer, VFP, SWP, EL0/syscall, multicore or physical-device validation here.

## First adaptation experiment

The new UART descriptor is `0x09010416`: section type, privileged read/write, execute-never, shared Device with `TEX=000`, `C=0`, `B=1`; `TRE=0` and domain 0 is a client. Descriptor fields were cross-checked against the primary [Linux v6.18 hardware definitions](https://github.com/torvalds/linux/blob/v6.18/arch/arm/include/asm/pgtable-2level-hwdef.h) and [Device mapping implementation](https://github.com/torvalds/linux/blob/v6.18/arch/arm/mm/mmu.c). These were references; no Linux implementation is linked into the payload.

This test is a small example of the intended native adaptation: program the target CPU's own memory attributes and address mappings for its peripherals. The PPMR fault is still measured and reported; no fake register value is supplied. The guest greeting proves this particular translated MMIO access completes in the emulator. It does not prove physical ordering, execute-never enforcement or equivalence to all ARM1176 PPMR behavior.

For XNU, the proposed change is to replace CPU-specific mapping setup and all PPMR save/restore consumers in boot/reset paths, provide correct MMU-off behavior, and implement native peripheral drivers. PPMR can affect accesses even with the MMU disabled, so a page-table entry alone cannot substitute for every use. This remains a port design, not an implemented Apple kernel patch. [S24]

## Reviewed architecture references

The Cortex-A53 manual describes execution-state transitions (§3.2.4), banked exception stacks (§3.2.5), HCR width and stage-2 controls (§4.3.36), AArch32 SCTLR (§4.5.27) and TTBCR (§4.5.42). These informed the original launcher and test setup. The ARM1176JZ-S manual identifies the peripheral-remap tuple and its semantics (§3.2.49); it is used for this shared CP15 register, not as a JZF-S VFP specification. [S24, S25]

Manual PDFs are retained privately with hashes. Public original source, runner and a compact result record are in `platform/baremetal/qemu-aarch32/`, `scripts/run_cpu_tests.py` and [the validation record](../validation/native-cpu-2026-09-23.json). The Apple artifact remains unchanged.

The hello-world extension and live terminal run are recorded separately in [the hello-world validation](../validation/native-hello-2026-09-23.json), with private build/serial evidence under `work/native-hello-001/` and a `work/cpu-demo.*` directory. The earlier six-check evidence is retained as history.

## What this changes for the native port

We now have a reproducible way to execute and inspect selected 32-bit privileged operations on an A53 software model. Basic entry, exception handling and one short-descriptor mapping work. The PPMR observation is a concrete compatibility gap, connected by static tracing to initialization and reset in the actual kernel. [Kernel trace](22-kernel-entry-contract.md)

Next acceptance work remains inside AHV-019: test the actual descriptor classes and review cache geometry/order; trace VFP and platform initialization; complete the loader handoff/reservation contract; then specify the native machine-layer replacement boundary. A GIC/timer diagnostic and eventual PinePhone bootstrap need their own platform implementation and physical evidence. No result here establishes that the unchanged kernel can run, or completes N1/N2 on the phone.
