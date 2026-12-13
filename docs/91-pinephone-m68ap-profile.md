# 91. Separate M68AP preservation profile

30 September 2026. AHV-026 is the active continuation. The accepted N45AP
bundle remains the default native entry; its performance follow-up remains
recorded in [Chapter 90](90-pinephone-spinlock-speed.md).

## Preservation and separation

The private baseline is `work/m68ap-native-20260930-001/known-good-n45/`.
Its manifest pins all thirteen live boot files plus the original root and clean
post-run data copies. The live `/native/` files are not replaced by this work.
The separate candidate is `phone-profile1/` in the same private work directory;
its own manifest records the inputs and preparation status; separate execution
reports retain the actual module pairings and measured results.
Firmware and derived images remain ignored and are not distributed.

The candidate retains the original iPhone1,1 4A102 root and stock `fstab`.
It gets an independent 512 MiB data volume inside a 1 GiB logical GPT disk.
The original storage nub now supports a checked logical disk window: capacity
and request bounds refer to that disk, and sector transport translates them
into a disjoint interval of the physical medium. The write opt-in remains
limited to the candidate's data partition. Root, logical GPT metadata, the
physical GPT, and the N45 volumes remain protected.

Zero origin/count retains the historical whole-medium behavior when bindings
are rebuilt. The bindings structure gained two fields; old compiled bindings
must not be combined with the new nub. The nub exports its completion counter
so paired reboot/heartbeat modules need not guess a structure offset. Private
integration also reviews every changed routine address and preserves the
root read-only continuation; a relocatable build alone is insufficient.

The physical plan selects unused eMMC space, beginning at 2 GiB and ending at
3 GiB. A full readback-verified rollback of that range is required before its
first write. Existing physical partitions and both GPT copies are compared
before and after. This does not repartition the physical disk.

A separate `/profiles/m68ap/` boot directory is selected once with marker `M`.
The optional selector extension consumes and verifies `D` before executing
that entry. `N` retains the existing N45 path. The SD recovery selector still
starts Jumpdrive by default; the existing ordinary native entry is unchanged.

## Device tree

The profile keeps the M68AP root identity and root-level button, wake, dock,
and charger nodes. It borrows the already implemented native hardware
subtrees (`cpus`, `memory`, `vram`, `arm-io`, and `aliases`), including the
working multi-touch/Z2 node for the phone. Boot-time memory reservations and
loader metadata come from the validated handoff, rather than zero-filled
stock loader placeholders. The serial is synthetic.

Cross-tree interrupt and function references must be repaired by matching
the transplanted PMU and retained charger. The first attempt exposed two
orphan interrupt parents and panicked during IOKit tree initialization.
Correcting them advanced startup. The inherited native `function-power_gate`
reference remains unresolved and is recorded as an existing limitation.
Unknown iPhone peripherals are not added as successful MMIO devices.

The partial QEMU route uses its previously validated disabled-hardware tree.
Using the phone tree with QEMU's shorter initializer instead causes an
EdgeIC MMIO abort. That result is not a physical-phone failure and does not
justify inventing an EdgeIC response. QEMU's diagnostic tree disables SPI2;
its rendered activation screen is not evidence of touch.

## Executed evidence

`qemu-window6` ran the new storage window and paired modules with the stock
iPhone root. SpringBoard rendered the original activation/emergency screen.
The clean-reboot token was sent at 120.09 seconds; `MACH Reboot` appeared at
121.70 seconds. The run recorded no panic. A complete read-only data copy
passed `fsck_hfs -dfn` with exit 0 and retained clean attributes `0x80000100`.
The complete root copy matched its original SHA-256.

The first stock boot created legacy HFSX directory metadata that a newer
host checker flags. A rollback copy was retained; standard fsck repaired only
the private data work copy before the repeated run. The unchanged stock root
also contains legacy folder-count metadata; its host-checker warning is a
baseline property, not a new root modification. Data fsck and root hash are
reported separately.

The physical install first retained and hash-verified a complete 1 GiB
rollback copy. All 64 write chunks passed readback. Neither physical GPT copy
nor the N45 root/data changed. Thirteen N45 boot files remained untouched;
the thirteen separate M68 files were also hash-verified after staging and
again after the phone run. The optional selector preserves the `N` path and
consumed `M` back to recovery marker `D`.

`phone-stock1` reached the framebuffer client at 35.1 seconds. The user
confirmed the stock activation/emergency screen, dragging the emergency
slider into the keypad, and opening the information panel by touch. The
capture records 384 contiguous, monotonic touch frames through the Z2/HID
path, with no panic, queue-full, request-failed, or unknown SPI-command marker.
This does not establish multi-finger behavior for the M68 profile.

After those checks, the clean-reboot token was sent at 314.6 seconds;
`MACH Reboot` appeared at 318.0 and Jumpdrive at 339.0. A complete 512 MiB
read-only data copy passed `fsck_hfs -dfn` with exit 0 and attributes
`0x80000100`, without any post-run repair. Its SHA-256 is
`f54931c8779e0ef232216e5428fd0cbe24524ec3879d0c8b90d3191bedde5607`.
The full original root copy remained
`14fbd2206049e6d48a17791a92c1ddda0ff82a71638f0b9bfdb4107dcc576b90`.
The N45 root/data, both physical GPT copies, both boot manifests, and recovery
marker `D` passed their post-run checks.

The user saw no screenshot effect. All six Volume Down presses reached the
guest as the existing screenshot chord, but recovery found no saved TIFFs or
DCIM directory. The cause is unproven; it is not evidence that screenshots
work, nor proof that activation is the only blocker.

CommCenter started. UART reports reliable-serial and SDIO startup failures,
and BTServer reports a missing Bluetooth service and all-zero address.
Baseband, proximity/ALS, vibrator, and audio routing remain unaccepted;
process startup is not hardware success. This work adds no success response
for unsupported MMIO. Existing read-only battery publication is observed.

The stock-screen physical gate passes. The home screen and Camera Roll have
not been reached on the phone. A later isolated QEMU candidate now reaches the
stock lock screen without the waiting-for-activation alert. It installs two
guarded lockdownd decisions and one guarded SpringBoard decision in memory;
both processes resume normally. QEMU clean reboot, data fsck, unchanged root,
and unchanged N45 hashes pass. The phone has not run that candidate.
Activation research and the remaining physical acceptance are in
[Chapter 92](92-iphone-offline-preservation-research.md). The requested full
acceptance still requires observed home-screen touch and Photos Camera Roll
with the same clean-reboot and integrity checks.
[Compact evidence](../validation/pinephone-m68ap-stock-2026-09-30.json).

## Physical home-screen acceptance, 1 October 2026

The owner’s exact candidate ran as the separate `M` entry. The user confirmed
that no waiting alert appeared, unlock reached the home screen, and Settings
and Photos responded to touch. No panic or failed transaction receipt was
recorded. The clean reboot returned through BSD shutdown and `MACH Reboot`
to Jumpdrive. Full read-only recovery copies preserved the M68 root hash and
passed data fsck with exit 0 and clean attributes `0x80000100`. N45 root/data
and both physical GPT copies stayed unchanged. All 39 files in the live
N45, M68 and retained stock M68 rollback directories matched their manifests.

The user reported no screenshot flash. Recovery found zero screenshots;
screenshot capture and saved-photo/Camera Roll acceptance remain open.
The current data hash is
`93c4dea01614b188171e15528463639023d9fba30c70856dc8926a4808fb6993`.
The stock-screen boot rollback and complete pre-run data copy are retained.
The selector remains `D`, and recovery exports eMMC read-only.
[Physical evidence](../validation/pinephone-m68ap-physical-2026-10-01.json).
