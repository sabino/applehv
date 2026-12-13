# Physical display bring-up and recovery

The immediate target is a visible diagnostic on the user's PinePhone v1.2a,
followed by a text console. This is separate from the adapted XNU/QEMU path.
An LED or successful upload does not establish a working panel.

## Hardware results

- The returning U-Boot SPL built in [chapter 65](65-pinephone-fel-spl-build.md)
  initializes DRAM and returns to FEL. Its returned header reports 3072 MiB.
  Two complementary address-dependent patterns in a 4096-byte page at
  `0x43000000` read back correctly; the original page is restored and checked.
  This is a small memory test, not a capacity or exhaustive reliability test.
  Evidence: `work/pinephone-fel-dram-001/report.json`; subsequent independent
  runs after resets are recorded in `pinephone-fel-dram-002` through `004`.
- A one-second whole-system watchdog reset returns through the existing SD
  FEL stub. USB disappeared at 1.044 seconds and re-enumerated at 1.598 seconds;
  a new A64 version query succeeded at 1.882 seconds. Evidence:
  `work/pinephone-watchdog-fel-001/report.json`.
- A second test issued `reset64` to an uploaded eight-byte AArch64 idle loop
  and recovered through the watchdog in 1.852 seconds. This alone does not
  prove the loop was reached. A separate 80-byte AArch64 entry marker turns
  the LED blue before idling: the Vimzo camera shows green before entry
  (frame 03), blue during execution (frame 11), and off after reset (frame 20).
  The new FEL endpoint answers an A64 version request. Evidence:
  `work/pinephone-watchdog-marker-physical-001/report.json` and its private
  frames. This establishes execution from DRAM plus automatic recovery.

No eMMC or SD writes occur in these DRAM/watchdog experiments. The earlier
8192-byte SD FEL stub and its Jumpdrive backup remain as described in
[chapter 63](63-pinephone-fel-iteration.md). Camera frames are private ignored
artifacts, never source fixtures.

## Watchdog contract

The [A64 manual](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
and [U-Boot watchdog driver](https://github.com/u-boot/u-boot/blob/127a42c7257a6ffbbd1575ed1cbaa8f5408a44b3/drivers/watchdog/sunxi_wdt.c)
define word registers `CFG=0x01c20cb4`, `MODE=0x01c20cb8`, and
`CTRL=0x01c20cb0`. CFG low bits `1` select whole-system reset; MODE `0x11`
enables a one-second interval and `0xb1` enables the maximum 16 seconds.
CTRL `0x14af` reloads it. Use word accesses, not byte-oriented MMIO reads.

For a bounded diagnostic, upload and verify first, then arm and launch. A
payload that deliberately disables the watchdog can still defeat recovery.
The watchdog interval is a recovery policy, not proof that code must have
finished by that time. A missing progress signal means its state is unknown.
Reinitialize DRAM after each full reset before another DRAM payload.

## Large-transfer failure and correction

The first LCD attempt did **not** execute. Its 10,123,040-byte upload returned
success in 26.412 seconds. The full readback failed with exit 2 and
`usb_bulk_recv() ERROR -7: Operation timed out` after 10.052 seconds.
Evidence: `work/pinephone-lcd-physical-001/upload.json`.

The pinned sunxi-tools `fel_lib.c` chunks sends to at most 512 KiB but submits
the remaining receive length in one libusb request with a 10-second timeout.
The oversized read is therefore unsuitable for this observed transfer rate.
Subsequent version requests also timed out. USBDEVFS_RESET completed but did
not restore FEL command handling; a physical power cycle restored it.

The replacement uploader uses small write/readback pairs, verifies every
chunk, and services an armed watchdog between chunks. It never starts an
unverified image. Any failed command stops further transfer commands; recovery
and the next USB identity are separate observations. Internal tool timeout
errors and host subprocess deadlines both mean unknown device state.

## Host access and observation

A temporary `/run/udev/rules.d/70-applehv-fel.rules` grants the active desktop
user access only to FEL VID/PID `1f3a:efe8` on the reviewed USB physical port.
It was installed via desktop authentication and disappears on host reboot.
This permits access after USB device numbers change; it is not a permission
grant for other phones or storage devices. Camera capture uses the authorized
Vimzo `/dev/video10` feed and ends after each bounded experiment.

The earlier QEMU window and verbose terminal are closed. Their logs and setup
frame captures remain available for the later XNU display integration.

## First bounded LCD launch

The corrected uploader verified all 78 chunks of the UART0-initializing
NuttX image, with full readback SHA-256
`3a5dfcce9b5e55e68ab813045506adff29c77170b906819a45d9a1969b94c810`.
It disabled the upload watchdog after verification. A separate 16-second
watchdog guard then covered `reset64 0x40080000`. The Vimzo camera capture
shows a dark panel, with no verified test pattern; the launch is not counted
as a display success. USB disconnected at 16.206 seconds, a new FEL endpoint
appeared at 16.707 seconds, and its version query succeeded at 17.039 seconds.
The camera exited cleanly after 21 seconds. Evidence:
`work/pinephone-lcd-physical-002/report.json` and private captured frames.

The next gate is boot-stage evidence, not an assumed longer startup time.
A separate 4096-byte pattern at SRAM `0x28000` survived a one-second watchdog
reset and the existing SD FEL stub, then read back exactly through FEL; its
original contents were restored and checked. This single physical trial
supports a retained boot journal, without assuming all resets preserve SRAM.
See [compact physical evidence](../validation/pinephone-physical-display.json).

Source validation at this checkpoint: 10 CTests and 236 Python tests pass;
the repository audit passes. Those checks do not establish physical LCD,
UART reception, touchscreen or native XNU execution.

## Retained logs move the physical frontier

Runs 003–008 retrieve a 4 KiB boot journal after watchdog recovery. The
first-window capture identifies an unset generic timer frequency. Initializing
`CNTFRQ_EL0` to the board's 24 MHz counter rate clears that assertion. Preserving
shared TCON clock/reset bits then allows TCON initialization to complete.
Explicit RSB bus setup and an AXP803 identity check clear the next PMIC failure.

Run 008 reads chip ID `0x51` (accepted by mask `0xcf == 0x41`) and records zero
returns for panel rails, DSI, D-PHY, ST7703 setup and DSI start. The display
engine returns `-1` from its PLL-lock wait, so framebuffer registration fails
and test-pattern rendering is correctly skipped. This is actual initialization
progress, not visible-display validation. The Vimzo camera's frame 032 shows the sideways phone with a dark screen.
An initial interpretation of that silhouette as background was incorrect;
comparison with illuminated run 005 confirms the camera remains aimed at it.

The journal now uses SRAM A1 `0x12000..0x12fff`, physically retention-tested and
restored, because DE initialization changes SRAM C ownership. Seed A1 only
after SPL, then retrieve it after watchdog recovery before the next SPL.
Full details and historical captures: [chapter 67](67-pinephone-sram-boot-log.md).

The latest source checks pass 10 CTests and 243 Python tests; the audit passes
(`work/physical-display-final-audit.json`). These runs did not write SD/eMMC,
and do not establish physical UART reception or XNU execution. The next
acceptance is successful DE initialization plus a camera-observed test pattern,
followed by legible framebuffer text.

## Replaying a bounded test

`scripts/run_pinephone_fel_lcd_upload.py` validates exact image/SPL hashes,
initializes DRAM and verifies every upload chunk. It does not execute the image.
`scripts/run_pinephone_fel_guarded_lcd_journal.py` consumes that passing upload
report and requires the same USB identity, an explicit physical USB port,
journal address and expected image hash. Both commands are plan-only unless
`--run` is supplied; use a fresh output directory for every execution.

Example after a reviewed upload, substituting its actual report/hash/device:

```sh
python3 scripts/run_pinephone_fel_guarded_lcd_journal.py \
  --upload work/UPLOAD/report.json --image-sha256 EXPECTED_SHA256 \
  --device BUS:DEVICE --port 3-1.2 --journal-address 0x12000 \
  --sunxi-fel work/sunxi-tools/sunxi-fel --camera /dev/video10 \
  --out work/NEW_RUN --run
```

The runner backs up/seeds SRAM, arms the 16-second watchdog and launches the
verified Image. It waits for a new FEL identity on the same port, captures and
decodes the journal, then restores and verifies SRAM. A transport error stops
commands; it does not trigger blind restore/retry writes. The optional camera
records bounded private frames. A passing runner means recovery and capture
passed, **not** that the panel rendered; inspect stage results and camera frames.

## Clock-access fix passes initialization (run 010)

Run 009 reads PLL_DE as zero before, immediately after, and after its attempted
write. Secure FEL after reset reads the documented default `0x03006207`, and
A64 CCU security switch `0x01c202f0` reads zero. The normal
[TF-A handoff](https://github.com/ARM-software/arm-trusted-firmware/blob/49d98cd549c3e2cb5fa4316e1ed365af4d95d9ba/plat/allwinner/common/sunxi_security.c)
sets the A64 clock classes to nonsecure before the OS. Our direct path skipped it.

Run 010 adds only that CCU handoff at EL3, preserving unrelated bits. Its
nonsecure PLL samples are now `0x03006207`, `0x81001701`, then `0x91001701`
(lock set). DE initialization, render setup and framebuffer registration return
zero, and the pattern routine completes. Frames 016, 032 and 048 still show a
dark phone screen: no visible test pattern is established. All driver returns
being zero is insufficient evidence of scanout/backlight operation.

The tracked guarded runner itself passes on hardware, including watchdog/FEL
recovery and verified SRAM restoration. This artifact's EL3 journal events
were overwritten by an old fixed-index stage3 write; patch0011 appends stage3
correctly for later builds. The retained late PLL readbacks remain valid.
Host gates after adding the tracked runner: 10 CTests and 249 Python tests,
plus repository audit, pass. The next hardware gate is diagnose final scanout
and backlight state and observe a real pattern before adding console text.

## First verified physical LCD pattern (run 012)

Run 011 finds R_PIO APB0 gate/reset bit0 clear before backlight setup. The
PL8–15 mux remains `0x77777` before, after and at the end of rendering: PL10
is still disabled, despite the helper's zero return. PWM and framebuffer
registers are populated; the UI DMA address matches the CPU framebuffer.

Patch0013 enables only the R_PIO gate/reset bit before PL10 configuration.
Run 012 reads mux `0x77277`, confirming PL10 function2. **Camera frame032 shows
the real LCD displaying the RGB pattern, translucent white rectangle and
circle.** The image hash is
`6396399df575c5b77910fefc6b3e4a6bd29b038f4ba57058501c45eb129949f6`.
All display initializers and framebuffer registration return zero. The
watchdog returns to FEL in 16.944 seconds, and SRAM restoration passes.

Private evidence: `work/pinephone-lcd-physical-012/report.json`, `decoded.json`,
`frame-032.jpg`; hashes are in the tracked validation manifest. The camera and
payload have stopped. This is a standalone NuttX display diagnostic, not XNU
or iPhone OS on the phone. No SD/eMMC sectors were written by these tests.

The next acceptance is legible text on this framebuffer, with explicit cache
maintenance for subsequent CPU updates, followed by integration of the verified
hardware sequence into the adapted XNU boot/display route. Physical UART
reception, touchscreen and long-running display stability remain untested.
Final host checkpoint: 10 CTests and 250 Python tests pass
(`work/physical-display-checkpoint-tests.log`); source audit passes.
