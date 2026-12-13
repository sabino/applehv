# 05. Boot chain, entry policies and authenticity

## Two different boot chains

The host's boot firmware initializes the actual machine. The guest's boot chain initializes the virtual Apple machine. They are not interchangeable. Copying an Apple ROM into RAM does not configure Allwinner DRAM, clocks or storage, and changing a guest device tree does not create physical host drivers.

The proposed host chain is:

```text
A64 internal ROM
  -> board-appropriate SPL and DRAM initialization
  -> TF-A BL31: EL3 runtime and platform services
  -> reviewed BL33/U-Boot handoff
  -> AppleHV at EL2 (future)
  -> virtual Apple board
```

R05 describes the documentary basis for this host-firmware direction. The detailed memory reservation, exception-level transition and payload packaging remain implementation tasks. TF-A may remain resident as secure firmware. “No Linux kernel” therefore does not mean “the only software executed after power-on is iOS.”

Inside the virtual board, the entry policy is chosen independently:

| Policy | First guest code executed | Claim allowed |
| --- | --- | --- |
| B0: ROM reset | A matching, verified ROM reset path | Full-chain candidate only after later stages are demonstrated |
| B1: LLB entry | A specified low-level bootloader entry | Earlier guest stage omitted |
| B2: iBoot entry | A specified iBoot entry and prepared state | Bootloader-to-kernel experiment |
| B3: kernel entry | Prepared kernel and boot arguments | Direct-kernel experiment |

Only B2 planning exists in this scaffold. It is modeled after the upstream N45AP recipe. The other policies are documentation categories, not command-line features. A B2 run may still need ROM contents for routines called later; that is not equivalent to executing its reset path.

## Authenticity is a vector, not a checkbox

Record at least six independent properties:

1. Provenance and byte identity of input files.
2. Runtime modifications to loaded guest memory.
3. Device-tree and boot-argument modifications.
4. Root-filesystem changes, including launch configuration.
5. Hardware substitutions, invented responses and omitted devices.
6. Which boot stages actually executed.

An immutable input hash establishes identity relative to that recorded file. It does not establish Apple signature validity, entitlement to use it, or an unmodified runtime. An original SpringBoard process can coexist with a patched kernel and a synthetic disk device. Such a result can be valuable while remaining unsuitable for a strict-fidelity claim.

## Initial manifest policy

The implemented manifest deliberately accepts only `boot_stage: iboot`, `authenticity: modified-or-unverified` and `boot_validated: false`. These restrictive fields prevent a hand-edited label from turning an input inventory into a successful boot certificate. Later evidence formats may record stronger claims only when independent validation exists.

Future modification records should specify component identity, change location or configuration key, expected original identity, purpose, review reference, applicability limits and whether the change is reversible. Do not apply an undocumented catch-all patch to an unfamiliar kernel. This repository provides no such patch engine.

## Reset and power semantics

Distinguish cold start, guest reset, host restart, guest shutdown, suspended state and snapshot restoration. Each has a different state contract. Guest reset must define which peripheral state persists, which storage writes are durable and whether the virtual real-time clock advances. A restored kernel that never re-executes iBoot cannot be reported as a cold boot.

Host power management must remain under host policy. Initially map guest power-off to a logged stop request rather than directly removing physical power. On a phone, storage flush, display shutdown, PMIC policy and thermal safeguards must be reviewed before physical shutdown is exposed.

## Full-ROM research gate

A future B0 implementation needs complete and authorized ROM inputs, accurately modeled reset state, memory aliases, ROM service dependencies and security-related peripheral behavior. Early ROM code can exercise features not reached by an iBoot-entry experiment. Avoid assuming that success at B2 proves B0 is a minor extension.

Nothing in the selected objective requires preserving a specific exploitable security flaw. Hardware emulation and boot-chain research can be developed using original synthetic test programs and documented interfaces without distributing exploit workflows.
