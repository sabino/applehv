# 12. Pinned QEMU-iOS integration

## What this integration is

The Python adapter creates a private work directory and an experimental launch plan for an external QEMU-iOS binary. It does not build the emulator, prepare/decrypt proprietary firmware or establish a boot result. Tests use a harmless fake executable to prove that preparation does not execute it.

The selected upstream base is `devos50/qemu-ios`, branch `ipod_touch_1g`, commit `501c85c4f8a3503965e38d5d4f30a02c4bc9171c`. The source pin was verified through the public GitHub API. The local implementation changes now have [a tracked patch series and tree lock](../integrations/README.md). Its output binary must still be built and audited on the user's host. [S05]

## Obtain and review the source

```sh
# Explicit network action; fetches pinned source into ignored vendor/ and
# replays the tracked local QEMU patches onto a local branch.
./scripts/bootstrap_qemu.sh
```

Read the pinned upstream README, author recipe and build configuration. The original candidate Linux configuration was:

```sh
cd vendor/qemu-ios
mkdir build-applehv
cd build-applehv
../configure --target-list=arm-softmmu --enable-sdl
make -j2
```

The exact build dependencies depend on that older fork and the Linux distribution. Inspect configure failures and use the repository's supported dependency versions rather than modifying build checks blindly. Record every local source/build change. Do not replace the source pin with current upstream QEMU and assume the custom Apple board remains available.

### Local Linux build and display fix, 23 September 2026

AHV-001 was completed on an x86_64 Omarchy host with GCC 16.2.1. The source was fetched at the pinned commit and a local-only `applehv/linux-build` branch records two iPod device type corrections in commit `ce94670`. No upstream source was copied into this repository. Configure and build logs, the patch, host identity, binary hash, and full machine-help output are retained under ignored `work/ahv-001/` on the validation host.

The working Linux configuration uses `--target-list=arm-softmmu --enable-sdl --disable-cocoa --disable-capstone --disable-pie --disable-slirp --disable-docs --disable-guest-agent --disable-tools --disable-werror --disable-linux-io-uring --disable-libnfs --disable-bpf --extra-ldflags=-lcrypto`. The disabled io_uring, libnfs, and eBPF options avoid incompatible current host APIs; they are not needed for the local-file, TCG iPod baseline. Warnings remain visible in the build log. Restoring those optional backends is a separate compatibility task.

`build-applehv/qemu-system-arm --version` reports 6.2.50, and `-machine help` lists `iPod-Touch`. The binary SHA-256 is `225ccb2fa9b418a1131dd434482c61acf14b3f0c016792d15d28c977772b61e5`. These checks establish a locally built emulator with the intended machine; guest boot is a separate acceptance gate.

The first two guest runs used that binary. A subsequent local-only QEMU commit `bfea11e` made 32-bit LCD pixels opaque so SDL no longer showed host content through the guest's white panels. The rebuilt binary SHA-256 is `4865aa328265da7c403151eb52e8a447e0ad3cefc252ce5a8854e0bbec0e50d9`. A third fresh run reached SpringBoard and visually confirmed the change. The source branch remains `applehv/linux-build`; it has not been published or merged upstream.

Check the resulting binary's version and `-machine help` output. The required machine name is `iPod-Touch`. A file being executable is not sufficient evidence that it implements this board.

### Local SYSIC experiment

Local commit `001ca3d` adds `-M iPod-Touch,...,sysic-epoch=3` for the observed M68AP 4A102 bootloader requirement at physical register `0x39a00044`. The normal default remains epoch 2. This startup-only property is an experimental hardware configuration, not an M68AP machine implementation. Its trace, binary hash and limitations are recorded in [the iPhone bring-up report](20-iphone-1g-4a102.md).

Run its optional integration check with the modified external executable:

```sh
python3 scripts/check_qemu_sysic.py vendor/qemu-ios/build-applehv/qemu-system-arm
```

The check creates temporary zero-filled ROM/entry placeholders and synthetic NOR, keeps the CPU paused, and exercises the actual physical register through QEMU's test interface. It covers default/selected values, ignored writes, reset, rejected runtime mutation and invalid startup values. It needs no Apple artifacts and is separate from the offline `make test` suite. It does not establish firmware compatibility or accurate behavior of other SYSIC registers.

### Local 4A102 display branch

The preserved `applehv/linux-build` branch is followed by local-only `applehv/4a102-display`: `aa11daa` fixes CLCD mask/status/W1C acknowledgement; `29706b7` adds TV-output completion and correct IRQ wiring, removing the older fixed-address RAM workaround. The resulting binary SHA-256 is `7f45369953321e7dfe273473874aa6c9aea45eed83631f77165b066ac9a5aa8f`. Both CLCD-only and combined display changes were followed by a fresh 3A101a home-screen regression. Neither is evidence of a complete GPU or functioning 4A102 UI. [Chapter 24](24-ipod-1g-4a102.md) records the exact driver evidence and remaining wait.

```sh
python3 scripts/check_qemu_lcd.py vendor/qemu-ios/build-applehv/qemu-system-arm
python3 scripts/check_qemu_tvout.py vendor/qemu-ios/build-applehv/qemu-system-arm
```

These optional tests execute no guest CPU and use only original synthetic input files. They check the external emulator's register behavior; the second also includes the first's CLCD regression. Pre-fix binaries fail the corresponding negative controls.

Trace-only follow-up `0e361cd` adds `-trace enable=ipod_touch_mbx_write`. Its binary hash is `0cff6dfd61ac12024e0d06a2fe9643c055dafc93739fb9e1e686ee8b68362374`; the combined display check passes. A private 4A102 run captures the MBX initialization transaction. This historical trace build does not implement GPU execution.

### Local CPU MBX branch

The local-only `applehv/4a102-mbx` branch preserves the preceding branches. Commit `0fca9e2f3049bb0a37f38eb49ae4f20972ffaa73` adds the MBX device, initialization/IRQ state and bounded BGRA fill batches. Commit `fc03af2d44c0c99041119885d6d8ee43cd36e879` adapts the CPU renderer from S5LBox `6f203ba550b49afadee008c7eb55373a838eed33`. The copied MIT source and license live inside the external GPL QEMU repository, under `hw/arm/s5lbox-mbx/`; the tracked patch series also contains this source and its notice for replay. QEMU RAM writes are staged and committed only after an accepted command, with normal dirty tracking. Unsupported commands produce no completion.

Current binary SHA-256: `c11bd2ccb19ef3c1a307e9980545bfaf7223891ba1cc22d27dd4b1378b51c621`. Fresh run 019 reaches the connect-to-iTunes setup screen. Visible run 018 uses the preceding renderer binary `ee189bd28289878027405d120586be895d03bc3bee0545af15636a5e11fcd27d`, before atomic write staging. The older 3A101a home screen was also checked with that preceding renderer. No host OpenGL/Vulkan renderer or GPU passthrough is involved.

```sh
python3 scripts/check_qemu_mbx.py vendor/qemu-ios/build-applehv/qemu-system-arm
python3 scripts/check_qemu_mbx_3d.py vendor/qemu-ios/build-applehv/qemu-system-arm
```

These optional integration checks use original synthetic geometry, textures and memory mappings. They respectively record 51 and 13 observations, each including the nine shared LCD observations. They do not boot Apple firmware. [Chapter 24](24-ipod-1g-4a102.md) separates their coverage from actual guest results and the remaining MBX limitations.

### Local diagnostic USB EP0 path

Local QEMU commit `d0ce126` completes one host-driven EP0 control read through
SETUP, guest-produced IN data and the OUT status packet. QMP machine properties
`usb-host-reset` and `usb-host-setup` deliver bus events; `usb-host-in` returns
one guest-produced packet as hex and signals IN completion; `usb-host-out`
accepts one hex packet, with an empty string for a zero-length status packet.
These are bounded diagnostic tokens, not a USB cable exposed to the host OS.
The [synthetic check](../scripts/check_qemu_usb_setup.py) and [guest result](25-legacy-device-setup.md)
show their current scope. A regular host USB client cannot enumerate this
device yet.

```sh
python3 scripts/check_qemu_usb_setup.py vendor/qemu-ios/build-applehv/qemu-system-arm
```

## Required local artifacts

The recipe expects a ROM file, an iBoot file, a NOR image and a prepared NAND **directory**. Their exact layout and identity must match the selected upstream guest experiment. An IPSW filename alone does not supply these inputs or prove that they work together. R01 and R02 document the reference's boot and preparation limitations.

This project deliberately omits instructions to obtain protected keys, exploit a device, bypass signatures or alter activation. Its inventory tools accept authorized, already prepared local artifacts. Keep originals outside the work directory and never pass the originals directly to a writable experimental device backend.

## Create and verify a manifest

Substitute paths to existing, authorized inputs. The labels describe the intended experiment, not a compatibility claim:

```sh
mkdir -p work
python3 -m applehv manifest-create \
  --bootrom /absolute/path/to/bootrom \
  --iboot /absolute/path/to/iboot \
  --nor /absolute/path/to/nor \
  --nand /absolute/path/to/nand-directory \
  --build-id 3A101a --os-version upstream-baseline \
  --output work/baseline-inputs.json

python3 -m applehv manifest-verify work/baseline-inputs.json
```

The unusual `upstream-baseline` label is intentional. Historical marketing-version labels around the earliest iPod build vary in descriptions; the exact build identifier is the experimental anchor. Investigate 4A102 only after the baseline is reproduced.

## Prepare a non-destructive run

```sh
python3 -m applehv prepare-run work/baseline-inputs.json \
  --qemu /absolute/path/to/qemu-system-arm \
  --run-dir work/baseline-run-001
```

Inspect `launch-plan.json`, `source-manifest.json` and `run.sh` before deliberately invoking `sh work/baseline-run-001/run.sh`. Use `--headless` during preparation for a console-only experiment. This invocation executes external code with access to local files; input-copy isolation is not an emulator security sandbox.

The plan selects TCG explicitly, disables normal guest networking and the interactive monitor, routes serial output to standard input/output, and records unimplemented-device logs. It follows the reference's `-cpu max` and `-m 1G` recipe choices without claiming those flags express a precise physical ARM1176 or guest RAM configuration. Revisit them only with a controlled comparison.

The NOR is attached with explicit raw format. The NAND path points at copied directory contents. Work copies, rather than `-snapshot`, protect originals from device code that writes files directly. No filesystem image is rewritten by the inventory commands.

## Evidence to collect

Capture source revision and dirty state, full compiler/configure output, binary SHA-256, machine-help output, launch arguments, input manifest, serial log, emulator log, display observations and host details. Record whether the run reached iBoot, kernel, root mount, launchd, first frame and responsive input as separate milestones.

A kernel panic, missing device or nonresponsive slider is evidence, not an instruction to relabel the run. Attach the earliest unexplained transition and a minimal reproduction using private input hashes. Do not attach copyrighted binary contents to a public issue.

## Known integration limits

The adapter does not prove the supplied binary corresponds to the source pin, validate NAND geometry, check ROM completeness or identify every firmware build. The older fork needed the recorded host build corrections. Three graphical runs of the upstream prepared N45AP build were performed locally. The guest can enter sleep without waking, and Safari logged suspend timeouts and abnormal exits. Neither observation establishes the cause. The current machine model is `iPod-Touch`; an iPhone board and iPhone firmware have not been run.

The iPhone1,1 1.1.4 / 4A102 archive was subsequently inventoried, but its normal-boot iBoot is an encrypted S5L8900 container and its root DMG is encrypted. Neither matches this adapter's raw prepared iBoot and page-directory NAND inputs. See [the M68AP inventory](20-iphone-1g-4a102.md) before designing a separate phone boot experiment.

## PinePhone clock compatibility

Local patch 47 defaults `applehv-pinephone-contract` to exact 24 MHz generic
counter/deadline conversion. Other machines retain their defaults. For an
older private Apple tree declaring 62.5 MHz, explicitly select
`-cpu cortex-a53,cntfrq=62500000` or prepare and verify a matching tree.
The [physical-feedback record](81-pinephone-qemu-physical-feedback.md)
describes the tested frequencies, MMC2 change and remaining native blockers.
