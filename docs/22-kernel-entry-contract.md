# 22. iPhone 4A102 kernel entry: first static contract

Date: 23 September 2026. AHV-019 / N0. **Static inspection; kernel execution and native compatibility untested.**

This was the first static step in the [native PinePhone plan](21-pinephone-native-port.md). A later [live iBoot handoff and PinePhone QEMU entry diagnostic](28-pinephone-xnu-entry.md) confirms the first boot-argument fields and executes the kernel to its PPMR fault. Neither result is a physical boot recipe.

## Identified entry

The unchanged decompressed 4A102 kernel has SHA-256 `82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f`. The updated `inspect-macho` reports:

| Field | Observed value |
| --- | --- |
| CPU type / subtype | 12 / 6: 32-bit ARM / ARMv6 |
| Entry command | `LC_UNIXTHREAD` at file offset `0x8bc`, command size 84 |
| State record | Flavor 1, count 17 words |
| Declared PC | `0xc00607ec`, matching the imported `__start` symbol |
| Entry bytes within file | Offset `0x587ec`, using the `__TEXT` segment mapping |
| Other declared registers | Zero, including r0, SP and CPSR |
| Later initialization target | `_arm_init` at virtual `0xc01a27bc` |

The zero registers are file metadata, not a usable initial CPU state. Entry code immediately reads through r0 and executes privileged instructions. A loader must provide the actual state. The virtual entry address is not an established PinePhone physical load address.

The parser's layout follows Apple's published Mach-O thread-command format and ARM thread-state declarations. The reference headers are pinned at XNU commit `f6217f891ac0bb64f3d375211650a4c1ff8ca1ea`. They explain the format; they are not the missing 933 kernel source or evidence of its runtime handoff. [Thread command](https://github.com/apple-oss-distributions/xnu/blob/f6217f891ac0bb64f3d375211650a4c1ff8ca1ea/EXTERNAL_HEADERS/mach-o/loader.h), [flavor/count](https://github.com/apple-oss-distributions/xnu/blob/f6217f891ac0bb64f3d375211650a4c1ff8ca1ea/osfmk/mach/arm/thread_status.h), [register layout](https://github.com/apple-oss-distributions/xnu/blob/f6217f891ac0bb64f3d375211650a4c1ff8ca1ea/osfmk/mach/arm/_structs.h).

## Observed bootstrap operations

Ghidra's entry listing was checked against the unchanged file bytes. The installed LLVM objdump independently decoded the entry and the later ARM initialization region; no new packages were needed.

| Code location | Observed operation | Required investigation |
| --- | --- | --- |
| `0xc00607f0` | Reads CPSR and sets IRQ/FIQ mask bits | Incoming privileged mode, execution state and exception setup |
| `0xc00607fc` | Reads r0-relative fields at offsets 8, 4, 12 and 16 | Exact boot-argument buffer and mapping contract |
| `0xc006080c` | Writes CP15 translation-base registers and selects control value 2 | A53 translation format, reserved bits, alignment and ordering |
| `0xc0060820` | Clears 5,120 words starting at the offset-16 field | Reserve 20 KiB (`0x5000`) for these observed writes; do not overlap live data or firmware |
| `0xc006084c` | Builds an initial mapping and subsequent mappings in 1 MiB loop increments | Address interpretation and descriptor semantics on both CPUs |
| `0xc006088c` | Uses another table at the first table base plus `0x4000` | High-vector mapping and table lifetime |
| `0xc00608fc` | Executes a fixed cache-maintenance loop, then TLB/I-cache operations | Cache geometry and supported maintenance semantics; cannot infer portability |
| `0xc0060928` | Programs domain control, then reads/modifies system control | Supported controls and required initial state on A53 |
| `0xc006095c` | Loads stack constant `0xc0004000` and subtracts `0x50` | Ensure the intended stack is actually mapped and reserved |
| `0xc0060964` | Converts r0 by subtracting the offset-8 value and adding the offset-4 value | Boot-argument physical-to-virtual relationship |
| `0xc0060974` | Branches to the literal target `0xc01a27bc` | Entry into `_arm_init`, in ARM instruction state |

The inferred roles of the first fields are below. Names express observed usage; they do not establish the whole structure's declared type or revision.

| Offset relative to incoming r0 | Width | Observed/inferred role |
| --- | --- | --- |
| `0x04` | 32 bits | Virtual base used in mapping and pointer conversion |
| `0x08` | 32 bits | Physical base used in mapping and pointer conversion |
| `0x0c` | 32 bits | Memory span decremented by 1 MiB per mapping iteration |
| `0x10` | 32 bits | Initial translation-table region address |

The mapping loop requires a positive span divisible by 1 MiB to terminate normally by reaching zero; other descriptor/alignment restrictions remain to be reviewed. The bootstrap must not choose arbitrary values merely to get past a branch. The required incoming MMU/cache state and physical placement still need a captured reference handoff or equivalent complete analysis.

## First initialization path

The branch literal and LLVM ARM decoding establish `_arm_init` as the next target. Its observed call order includes CPU/thread/processor bootstrap, a first `_PE_init_platform` call at `0xc01a2898`, `_arm_vm_init` at `0xc01a28d0`, physical copying/cache operations, VFP initialization, another `_PE_init_platform` call at `0xc01a2a78`, and `_machine_startup` at `0xc01a2a80`.

A CP15 read at `0xc01a2a04` uses the tuple `p15, opc1=0, CRn=c15, CRm=c2, opc2=4`. The follow-up identified this as ARM1176's Peripheral Port Memory Remap Register (PPMR). It controls peripheral memory attributes/routing and can affect accesses with the MMU off. The value is saved at `_ppmr_reg` (`0xc01d8808`) and copied into the low reset area at `_Reset_low_ppmr` (`0xc005e030`). That area's code writes the same CP15 tuple at `0xc005e050`. Adapting just the first read therefore leaves another CPU-specific path. [S24]

An original supervisor test now reproduces an Undefined exception for this read on **QEMU 11.1.1's Cortex-A53 model**, with CP15 trapping to EL2 disabled. It records the fault without supplying a fake value. This is model evidence, not physical A53 measurement or a complete fix. See [executed CPU tests](23-aarch32-cpu-tests.md).

Ghidra's current `disassemble` helper returned the next already-defined instructions at `0xc01a2d94` when asked for the still-undefined region at `0xc01a27bc`. That returned listing was not treated as `_arm_init` code. LLVM's `--disassemble-all` decoded the requested bytes; ordinary `--disassemble` showed no instructions because these Mach-O sections were classified as DATA. Future automated analysis must check returned instruction addresses against the requested range.

## Memory and platform follow-up

Ghidra's `_arm_vm_init` decompilation corroborates the four boot-argument fields above through `_gVirtBase`, `_gPhysBase`, `_mem_size` and `__cpu_ttep`. After the initial `0x5000` table region, it advances `__avail_start` by eight `0x1000` allocations while installing coarse-table entries covering virtual `0xe0000000..0xe07fffff`. That is another 32 KiB in this observed path, not a complete reservation budget. `_pmap_bootstrap` precedes `_printf_init`, `_panic_init` and console setup; a new bootstrap needs its own diagnostic output before this point.

`_pe_arm_get_soc_base_phys` finds the `arm-io` device-tree entry, copies its `device_type`, and takes the second word of `ranges` as the SoC physical base. `_pe_arm_init_interrupts` locates the master interrupt controller and timer and maps their `reg` offsets relative to that base. It then requires the platform string `s5l8900x-io` and performs Samsung-specific accesses:

- Timer writes at offsets `0x88`, `0xa8`, `0xac`, `0xa0`, `0xa4` and `0xf4`.
- Interrupt-controller read/modify/writes at offsets `0x0c` and `0x10`, setting bit `0x80`.
- Timebase setup with the S5L8900 FIQ-handler reference.

Pointing those device-tree entries at A64 peripherals cannot implement their different register protocols. This is a concrete replacement boundary for the native timer/interrupt layer. Function names and decompiler types remain interpretation aids, not recovered source declarations.

Private `work/native-cpu-001/` holds the decompilations, reset listing, literal values and input/manual hashes. All 400 returned instructions in the VM/interrupt listing batches matched the unchanged kernel bytes (batches include some adjacent code). No Apple code or binary patch was added to git.

## Tooling change and verification

`inspect-macho` now inventories `LC_THREAD` and `LC_UNIXTHREAD` state records. It decodes the 17-word 32-bit ARM flavor into r0-r12, SP, LR, PC and CPSR. Other CPU/flavor combinations remain explicitly undecoded. Records must fit inside their own load command, and the total is limited to 1,024 states to bound output. Empty/truncated records and incorrect counts for the supported ARM flavor are rejected.

Original synthetic tests cover register decoding, both commands, multiple flavors, foreign CPU types, command-local bounds, malformed counts and the global record limit. The command was then run on the real local kernel and retained `executed: false`; the input hash remained unchanged.

Private evidence is under `work/native-entry-001/`: parser output, input inventory, Ghidra responses and LLVM listings. No Apple instruction bytes or derived patch is added to the repository.

## Next acceptance test

Before a kernel port is selected:

1. Resolve the remaining boot-argument fields and continue tracing the memory/platform call paths beyond the functions recorded above. Separate observed facts from field-name hypotheses.
2. Extend the executed original supervisor tests to the kernel's remaining CP15 tuples, descriptor classes, cache operations and VFP assumptions, with reviewed expected outcomes.
3. Capture the reference loader handoff where possible: actual PC, CPSR, r0, memory layout and control-register state. Zero-valued Mach-O metadata cannot supply this evidence.
4. Decide whether to adapt the original binary with a separately implemented native platform layer or reconstruct a buildable kernel. Record missing interfaces and ABI consequences before making patches.

For hardware preparation, the user has a microSD and reader but no serial cable. The user reports the card has counterfeit capacity. Inspection of its existing boot files found JumpDrive markers in its initramfs; Linux advertised 500 GiB and one 49 MiB FAT partition. This proves neither actual capacity nor successful boot. No capacity write test, formatting or flash was performed, and unrelated personal files were not opened. Local device/mount details remain in private `work/native-entry-001/sd-observation.json`; a future action must rediscover the device rather than reuse its current name.

Jumpdrive is a recovery route for exposing phone storage over USB, not a prerequisite for booting a custom image from a card written in a reader. Use verified media for development and persistence tests. Read-only phone identification through existing postmarketOS can precede the custom image. A reviewed PinePhone-compatible serial connection is needed for the initial serial diagnostic milestone. The phone itself has not been accessed. [Jumpdrive](https://github.com/dreemurrs-embedded/Jumpdrive#readme), [PINE64 microSD installation](https://pine64.org/documentation/PinePhone/Installation/Installation_to_the_microSD_card/).
