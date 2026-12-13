# 63. Returning PinePhone FEL diagnostics

## Purpose and limits

FEL provides an upload/run/return loop through the A64 BootROM USB handler.
Jumpdrive is a separate Linux recovery system: its telnet and mass-storage
interfaces disappear when rebooting into FEL. A successful returning SRAM probe
does not initialize DRAM, display or XNU. A faulted or nonreturning payload may
need a physical power cycle; the ROM is not a debugger that can preempt arbitrary
code. Source: [linux-sunxi FEL](https://linux-sunxi.org/FEL) and
[A64 memory map](https://linux-sunxi.org/A64/Memory_map).

## Original payload

`platform/baremetal/pinephone-fel-probe/` implements a 112-byte AArch32 routine
at `0x10000`. It sets blue, waits a bounded number of iterations, sets red and
returns through `bx lr`. It preserves SP, LR and callee-saved registers and uses
read/modify/write for only PD18/PD19/PD20 modes/data. It does not touch clocks,
PMIC, DRAM or storage. See that directory's README for primary hardware sources.

```sh
python3 scripts/build_pinephone_fel_probe.py --out work/new-fel-build
python3 scripts/run_pinephone_fel_probe.py --manifest work/new-fel-build/manifest.json
```

The second command is plan-only. A physical run additionally requires `--run`,
an explicit reviewed USB `--device BUS:DEV`, a local `--sunxi-fel` executable
and a fresh `--out` directory. It checks A64 identity, uploads at `0x10000`,
compares a full SRAM readback, executes once and requests the FEL version again.
A timeout is recorded without retrying execution. LED observation is recorded
separately; a red LED alone does not establish return to FEL.

## SD entry and restoration

The user authorized using the current SD card for FEL entry provided Jumpdrive
can be restored. The existing FAT partition begins at sector 2048; the FEL
stub replaces only bytes 8192 through 16383 of the SD bootloader area, outside
that partition. This is a different operation from replacing `Image.gz`.

The original 8192-byte region has been read through Jumpdrive, transferred to
the host, and independently SHA-256 checked. Backup:
`work/pinephone-fel-card-backup-001/jumpdrive-offset-8192.bin`, SHA-256
`359d287003624b53487a55d90a844a6bd9f76fc8a14c216f3690937203f904c3`.
The metadata records SD identity and exact partition bounds. This is not a
full SD backup or capacity test. eMMC is excluded.

Before writing, identify the SD again, unmount its host partitions and verify
the current boot region still matches the backup. Verify the source-built
8192-byte eGON stub length and checksum, write only that region and read it
back. On return to Jumpdrive, restore the exact saved region using the card
reader after identifying the card again, then verify readback. Do not reuse
transient `/dev/sdX` names from an earlier connection.

Physical staging and execution results are recorded separately from builds.
The first acceptance is an A64 FEL version response, a matching probe readback,
and another successful version response after `bx lr`; repeat once to prove
iteration without reboot or another storage write.

## First physical execution

The source-built 8192-byte stub (SHA-256
`7b258cddd38804f5d3c7f5fe13f4bf77387795822e5e651bca01239ab2ca829d`)
was copied to Jumpdrive RAM, hash-checked, then written only to the reviewed SD
region after checking the original hash again. Readback matched. The FAT
partition and eMMC were not written by this operation. `reboot` alone did not
restart the initramfs; after sync, `reboot -f` entered FEL (`1f3a:efe8`).

Three runs of the 112-byte probe (SHA-256
`869ae00a1aefda07eb870d7e45eb3b36308ddf5c33f7033ba9744aba77a9bf52`)
passed full SRAM readback and a post-execute A64 version request without another
reboot. Evidence: ignored `work/pinephone-fel-physical-001/report.json` and
`work/pinephone-fel-physical-002/report.json`. Host access required a temporary
user ACL on this USB device, granted through desktop authentication; no persistent
udev rule or package was installed.

An initial byte-oriented FEL `read` of GPIO MMIO misleadingly returned PD_CFG2
`0x77`, PD_DATA `0`. GPIO requires word accesses: `sunxi-fel readl` returned
PD_CFG2 `0x77711177`, PD_DATA `0x00080000`, matching the intended pin modes and
final red output. Do not treat byte reads of these registers as register state.
The user confirmed blue followed by red on the third run. The SD currently boots FEL; restoring its saved boot region
restores the previous Jumpdrive path.

## Reproducible host tools and FEL-entry stub

The host utility and SD-entry stub were built without installing packages. The
linux-sunxi checkout is pinned to commit
[`d7bbd172a5da601a08f94479de308c6fb714a19a`](https://github.com/linux-sunxi/sunxi-tools/tree/d7bbd172a5da601a08f94479de308c6fb714a19a)
(reported version `v1.4.2-208-gd7bbd17`). The eGON packer source and format
header are from U-Boot v2026.01 commit
[`127a42c7257a6ffbbd1575ed1cbaa8f5408a44b3`](https://github.com/u-boot/u-boot/tree/127a42c7257a6ffbbd1575ed1cbaa8f5408a44b3)
(`tools/mksunxiboot.c`, `include/sunxi_image.h`). A small local host-compatibility
header supplies only standard endian/alignment definitions required by that
source; the upstream packer itself is not copied into tracked source.

```sh
git clone --filter=blob:none --no-checkout \
  https://github.com/linux-sunxi/sunxi-tools.git work/sunxi-tools
git -C work/sunxi-tools checkout --detach \
  d7bbd172a5da601a08f94479de308c6fb714a19a
cd work/sunxi-tools
make -j2 sunxi-fel

mkdir -p build-fel-local/include/linux
curl -L --fail --silent \
  https://raw.githubusercontent.com/u-boot/u-boot/127a42c7257a6ffbbd1575ed1cbaa8f5408a44b3/tools/mksunxiboot.c \
  -o build-fel-local/mksunxiboot.c
curl -L --fail --silent \
  https://raw.githubusercontent.com/u-boot/u-boot/127a42c7257a6ffbbd1575ed1cbaa8f5408a44b3/include/sunxi_image.h \
  -o build-fel-local/include/sunxi_image.h
cat > build-fel-local/include/linux/types.h <<'EOF'
#include <stdint.h>
typedef uint32_t __le32;
EOF
cat > build-fel-local/include/linux/compiler_attributes.h <<'EOF'
#define __packed __attribute__((packed))
EOF
cat > build-fel-local/imagetool.h <<'EOF'
#include <stddef.h>
#include <endian.h>
#include <sunxi_image.h>
#define cpu_to_le32(x) htole32(x)
#define le32_to_cpu(x) le32toh(x)
#define ALIGN(x, a) (((x) + ((a) - 1)) & ~((a) - 1))
EOF

clang --target=arm-none-eabi -fuse-ld=lld -march=armv5te -marm \
  -g -Os -fpic -Wall -Wextra -fno-common -fno-builtin \
  -ffreestanding -fno-strict-aliasing -fno-stack-protector \
  -nostdlib -Wl,-N -T fel-sdboot.lds \
  -o build-fel-local/fel-sdboot.elf fel-sdboot.S
llvm-objcopy -O binary build-fel-local/fel-sdboot.elf \
  build-fel-local/fel-sdboot.bin
gcc -std=gnu11 -O2 -Wall -Wextra \
  -Ibuild-fel-local/include -Ibuild-fel-local \
  -o build-fel-local/mksunxiboot build-fel-local/mksunxiboot.c
build-fel-local/mksunxiboot build-fel-local/fel-sdboot.bin \
  build-fel-local/fel-sdboot.sunxi
```

The generated host binary SHA-256 is
`2679fbcbdf463c225bf142df5c7b8b2d6b6bb5e681c2ab8a3c5cdad1f3397abc`; the
stub SHA-256 is
`7b258cddd38804f5d3c7f5fe13f4bf77387795822e5e651bca01239ab2ca829d`.
The stub is exactly 8192 bytes, has `eGON.BT0` magic, a `0x2000` length field,
and verified checksum `0x246b3ea7` using U-Boot's `0x5f0a6c39` checksum stamp.
The physical run reported above used that exact stub hash. `sunxi-fel --help`
and `--list-socs` were host-only checks; no device enumeration was done as part
of this build recipe.

## Camera feedback

A fourth successful returning run was captured with the user's authorized USB
webcam at four frames per second for seven seconds, without audio. Visual
inspection of frames 08 and 16 confirms blue followed by red; the screen remains
dark in FEL. Frames stay in ignored `work/pinephone-camera/`; the source-tracked
[validation record](../validation/pinephone-fel-iteration.json) identifies them.
Camera capture is stopped after the bounded test. This provides physical visual
feedback for later panel tests, not display initialization evidence.


A fifth returning run was captured through the user's preferred Vimzo virtual
camera (`/dev/video10`). Its inspected frames 08 and 16 again show blue then
red. Subsequent observations use that shared feed, not the physical camera
endpoint directly.

## Larger payloads and recovery

The later [physical display iteration](66-pinephone-physical-display-iteration.md)
adds returning SPL/DRAM validation, AArch64 execution, automatic watchdog
recovery and chunked LCD upload. A port-specific temporary uaccess rule under
`/run/udev/rules.d/` now permits FEL access after re-enumeration and disappears
on host reboot. The initial per-device ACL described above was sufficient for
returning probes but did not survive a device number change.

Command reports now include elapsed time and distinguish a host deadline or
nonzero tool exit from a successful return. A deadline means the device state
is unknown; runners do not infer a guest hang or blindly execute again.
