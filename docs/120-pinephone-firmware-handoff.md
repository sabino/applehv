# 120. PinePhone firmware handoff comparison

Both physical snapshots are complete: retained eMMC Tow-Boot 2023.07 007 and
SD U-Boot 2020.07 execute the same native-RSB snapshot Image. Each records
46 PMIC registers, 102 clock/GPIO words and five explicitly unavailable inner
display words. The owner accepts eMMC Camera preview, shutter/thumbnail,
Photos and complete Power-slider poweroff. Both standalone probe allowances
are consumed; do not retry either one.

AHV-056 covers the installed 7E18 Camera/CSI, display/DE2/TCON, MMC and
battery/charger/input handoff and the original USB/TWI1 lease prerequisites.
The [complete numeric comparison](../validation/pinephone-firmware-handoff-diff-2026-10-07.json)
contains 26 changed records. Existing masked policies handle or preserve the
other owned fields; no additional runtime change follows Camera acceptance.
USB enumeration, stock rotation, vibration, Wi-Fi and legacy daily eMMC
profile promotion retain their separate acceptance gates.

## Observed failure and capture point

The eMMC 7E18 diagnostic records `0b/15/00/f9/ec` for AXP803 registers
`28/17/1b/12/13`. All five reads succeed. DLDO3/analog power is already on
at 2.8 V; ELDO3/digital power is off with selector zero. ALDO1/I/O is on at
1.8 V. The existing strict capture guard rejects the enabled analog rail
before acquiring hardware. Cleanup succeeds with no owned state to restore.

This reading occurs after the native display initializer and XNU startup.
It does not, by itself, locate the change in firmware rather than the native
initializer. The comparison captures the same **booti entry before native
board initialization** under both loaders. Preserve the complete capture,
loader version, medium presence and preceding boot route. Differences in
battery/source status, GPIO pad levels and card presence need context.

## Original read-only snapshot

[The builder](../scripts/build_pinephone_handoff_snapshot.py) creates a small
original Linux Image-shaped AArch64 program. Its first branch arms the
existing 16-second explicit-trial WDOG0 entry before stack/MMU setup. It
verifies the PinePhone FDT, prints the snapshot and waits for automatic
recovery. It executes no XNU, filesystem, storage or DMA operation. The
trial router arms F; no runtime deadline is added to an iOS profile.

[The capture plan/decoder](../applehv/firmware_handoff.py) records:

- All 22 AXP803 regulator outputs, their enable state and programmed voltage;
  DC1SW follows DCDC1 and RTC LDO is the source table's fixed 3 V output.
- Power-source/battery status, charger configuration, BC detection, USB input
  controls/current limit and the ADC fields already used by the battery driver.
- CCU PLLs/parents, bus gates and resets, CSI receiver/MCLK, DE2, TCON/DSI,
  MMC0/1/2, USB PHY/OTG/host gates, TWI0/1/2 and R_APB0.
- DE2's internal core/bus gates, reset lines and dividers and TCON0 DCLK when
  the parent bus is enabled and out of reset. Otherwise the value is explicitly
  unavailable; no clock/reset write is made to manufacture a readable value.
- Mux, data, drive and pull fields across PB/PC/PD/PE/PF/PG/PH and PL,
  including PH0/1 touch TWI0 and PH2/3 sensor TWI1.

[The RSB reader](../platform/common/pinephone-handoff/rsb_snapshot.c) requires
an already clocked, idle bus and PL0/PL1 in RSB mode. Its optional
`--native-rsb-init` build uses the working native controller reset, `0x7c`
interface mode and PMIC hardware-address `0x3a3` to runtime-address `0x2d`
assignment. That mode writes the PMIC interface configuration, not power or
charger registers. Raw clock/GPIO values precede transport initialization;
PMIC values are labelled **after native RSB transport initialization**.
Both loaders must use that same capture sequence for the diff.

The subsequent reads issue only RD8 commands. Completion status is acknowledged
and saved idle writable transport configuration is restored with readback.
The DATA receive observation is retained in UART, rather than falsely required
to equal a transmit-buffer write. No voltage, input limit, charger, clock,
reset or mux is changed. The default build omits PMIC interface initialization.
A missing bus, NACK, timeout or failed configuration restore makes the capture
incomplete. The early watchdog remains the recovery path after any failure.

The decoder rejects missing, duplicate, malformed or failed values, mismatched
coverage, wrong CPU and a claimed inner-register read that contradicts its
parent gate/reset. A programmed selector is not a voltage measurement.
No Apple code, bootloader, GPT, protected OS window or SD file is changed.

Register provenance is the pinned Linux v6.12
[AXP803 regulator table](https://github.com/torvalds/linux/blob/v6.12/drivers/regulator/axp20x-regulator.c),
[AXP register definitions](https://github.com/torvalds/linux/blob/v6.12/include/linux/mfd/axp20x.h),
[A64 CCU](https://github.com/torvalds/linux/blob/v6.12/drivers/clk/sunxi-ng/ccu-sun50i-a64.c),
[R-CCU](https://github.com/torvalds/linux/blob/v6.12/drivers/clk/sunxi-ng/ccu-sun8i-r.c),
[DE2 CCU](https://github.com/torvalds/linux/blob/v6.12/drivers/clk/sunxi-ng/ccu-sun8i-de2.c),
[A64 pinctrl](https://github.com/torvalds/linux/blob/v6.12/drivers/pinctrl/sunxi/pinctrl-sun50i-a64.c),
[R pinctrl](https://github.com/torvalds/linux/blob/v6.12/drivers/pinctrl/sunxi/pinctrl-sun50i-a64-r.c)
and [RSB driver](https://github.com/torvalds/linux/blob/v6.12/drivers/bus/sunxi-rsb.c).
The existing AXP803 battery/input driver supplies the separately reviewed
charger/current-limit field policy. Downloaded reference sources stay ignored.

## Execution and remaining gates

Synthetic electrical decoding, completeness/failure, inactive/busy RSB,
no-write rejection, bounded timeout and transport restoration tests pass.
The initial snapshot and expanded internal-clock snapshot cross-build.
Full source checks pass 65 CTests and 700 Python tests, with no skips using
the isolated pinned CPU emulator. The final 14,928-byte snapshot Image
is deterministic; guarded profile/router
dry-run, publication and exact restoration pass on a host file fixture.
The first eMMC probe captures clock/GPIO fields but aborts before PMIC access:
its compiler-emitted callback table was linked at zero. U-Boot's abort handler
resets to sticky Jumpdrive recovery without buttons; all 12 protected intervals
and 234 boot files pass recovery. That incomplete capture is retained. The
corrected fixed-address Image executes its complete snapshot in an original
ARM64 CPU/MMIO fixture and preserves bus configuration without PMIC writes.
Both final captures and their physical diff now pass; the initial diagnostics
below remain historical evidence. See the
[execution receipt](../validation/pinephone-firmware-handoff-2026-10-06.json).

The next probe records all 102 clock/GPIO words and five conditional display
words, but its PMIC reads are rejected by an overly strict prerequisite.
Tow-Boot leaves R_APB0 gate `0x89`, reset `0x08` and PL0/1 mux 2. The primary
A64 R-CCU table assigns PIO gate bit 0 and RSB gate/reset bit 3; reset bit 0 is
undefined. The corrected reader requires both gates and only the RSB reset.
It neither sets the undefined bit nor introduces a temporary clock/reset
lease. The compiled C and ARM64 fixtures now use reset `0x08` explicitly.

The third probe also fails all PMIC reads. Its UART SSH link subsequently
times out; interrupted recovery stops before region reads and resumes
udiskie/gvfs. After access returns, the exact orphan reader is identified and
released, then protected recovery passes 12 intervals and 244 boot files.
No network profile or route is changed.

The fourth probe records the idle transport and all clock/GPIO values, but
RD8 reports status `0x100` for every PMIC read. The DATA readback remains the
last received byte despite a transmit-buffer write. It automatically returns
to Jumpdrive; protected recovery passes 12 intervals and 249 boot files.
This incomplete diagnostic is retained, not used as a PMIC snapshot.

The final owner-authorized eMMC probe instead reproduces the native RSB
initialization. Every PMIC read and idle configuration restore succeeds.
Its 16-second early watchdog automatically returns to eMMC Jumpdrive without
buttons. Continuous UART closes with the remote acknowledgement and SSH exit
zero. No XNU, OS write, PMIC power-setting write or clock/mux write executes.
The probe observer initially waited for a marker the eMMC router does not
emit; the retained full UART separately proves the actual recovery. This
observer error causes no additional boot.

The final probe's fresh protected recovery passes all 12 intervals and 254
boot files. M68, N45 and 7E18 bytes, GPTs, user-area boot prefix and the unused
gap match their baselines. The 7E18 HFS volumes and AHVBOOT pass clean-bit/fsck
checks; the unchanged legacy N45 root retains its documented baseline dirty
bit. udiskie/gvfs resume before the next staging window.

## Camera adoption candidate

The shared power guard now permits a verified inherited 2.8 V DLDO3 analog
rail. The exact-kernel binding enables this policy only for 7E18; legacy
4A102 remains strict. ELDO3 digital power must start off, and an enabled
shared ALDO1 must already be 1.8 V. Already-correct voltage/enable fields
need no write. Wrong voltages, an enabled digital rail or unowned state
still reject before acquisition. CSI/DMA quiescence and masked rollback
preserve unrelated consumers and restore the inherited state on release.

Compiled fixtures reproduce the observed `0b/15/00/f9/ec` PMIC state: only
digital power is set, OV5640 identifies, analog power never toggles, and
release restores all owned fields. Failure/voltage/ownership fixtures and
both-build adapter crosslinks pass. The 7E18 Camera service is 32,180 bytes,
SHA-256 `1539b8129a2d0efad112b46c672a4331171d6fb1fadbd43a1093148f7c5ca2e3`.
Its original kernel provider/JPEG path changes no Apple userland text.
The explicit trial derives from the accepted enlarged-RAM COW profile;
activation, touch and battery stay present, and new photos are RAM-only.

For the physical test, boot once with continuous UART, ask the owner to check
preview, shutter/thumbnail, opening the photo in Photos and full Power-slider
poweroff, then **wait for the reply**. Kernel timer pets have no runtime
deadline. Do not close UART, recover or boot another candidate while the
owner is testing.

The owner subsequently reports every requested check passed and reinserts
the SD. This records physical acceptance of preview, shutter/thumbnail,
opening the photo in Photos and complete backlight-off Power-slider shutdown.
The uninterrupted UART records three successful Camera power/stream starts,
clean CSI cleanup, stock `RB_HALT`, successful native storage drain and
AXP803 OFF_CTRL `0xc3`. There is no `cs_invalid_page` marker. The new photo
was RAM-only; this gate does not repeat the earlier persistence acceptance.
The same capture then records SD U-Boot 2020.07, `mmc 0:1 /boot.scr` and
Jumpdrive, confirming the preserved SD override. Capture closes only after
the owner's reply, with remote acknowledgement, SSH exit zero and resumed
udiskie/gvfs. Fresh post-Camera recovery passes all 14 intervals, the exact
staged boot-file tree and clean 7E18/FAT checks. Protected OS and SD bytes
remain unchanged.

The single SD comparison then sources the identical guarded probe once from
AHVBOOT, without staging or modifying the SD router. The 16-second early
watchdog and retained RTC F record recover to SD Jumpdrive automatically in
25.589 seconds since source, without buttons. All reads and transport restore
succeed. UART closes with the remote acknowledgement and SSH exit zero.
Fresh post-SD recovery passes 14 protected intervals and all 265 boot files;
7E18 root/data and FAT pass clean-bit/fsck checks, protected OS/SD bytes are
unchanged, reserved windows remain ignored, and udiskie/gvfs resume.

The following comparison and host fixtures do not change runtime code.
The eMMC hand acceptance above therefore remains the physical acceptance
for the corrected Camera candidate. Its RAM-only photo does not add a new
persistence claim. Daily-profile promotion and SD-free legacy menu tests
remain AHV-055 work.

## Complete two-loader diff, 7 October

The [numeric record](../validation/pinephone-firmware-handoff-diff-2026-10-07.json)
preserves every raw PMIC/MMIO value, both decoded states, the 26 changed
records, primary-source hashes and recovery receipts. Both probes use Image
SHA-256 `e6cc7579773c7cc258575dd95ea61301a3c0d31d5720d7dc455566c385aefc07`.
Clock/GPIO reads precede RSB initialization; PMIC reads follow only interface
mode/runtime-address assignment. Each run follows its own Jumpdrive warm
reboot. eMMC has no SD; the SD run has a card. Battery/source/ADC and pad-level
differences therefore cannot be attributed solely to firmware.

All 22 regulator outputs are below. Voltages are **programmed mV**, including
selectors of disabled outputs; they are not measured rail voltages. RTC LDO
is the primary source table's fixed output.

| Output | eMMC Tow-Boot | SD U-Boot |
| --- | --- | --- |
| DCDC1 | on / 3300 | on / 3300 |
| DCDC2 | on / 1100 | on / 1040 |
| DCDC3 | on / 1100 | on / 1100 |
| DCDC4 | off / 1100 | off / 1100 |
| DCDC5 | on / 1200 | on / 1200 |
| DCDC6 | on / 1100 | on / 1100 |
| ALDO1 | on / 1800 | on / 1800 |
| ALDO2 | on / 1800 | on / 1800 |
| ALDO3 | on / 3000 | on / 3000 |
| DLDO1 | on / 3300 | on / 3300 |
| DLDO2 | on / 1800 | on / 1800 |
| DLDO3 | on / 2800 | off / 2800 |
| DLDO4 | on / 1800 | on / 3300 |
| ELDO1 | on / 1800 | on / 1800 |
| ELDO2 | off / 700 | off / 700 |
| ELDO3 | off / 700 | off / 1800 |
| FLDO1 | on / 1200 | off / 1200 |
| FLDO2 | on / 1100 | on / 1100 |
| LDO_IO0 | off / 3300 | off / 3300 |
| LDO_IO1 | off / 3300 | on / 1800 |
| DC1SW | on / 3300 (DCDC1) | on / 3300 (DCDC1) |
| RTC LDO | fixed / 3000 | fixed / 3000 |

Both captures have charger enabled, BC enabled, battery present, charger
controls `33=c5 / 34=45`, USB controls `30=01 / 35=18`, and a 500 mA input
limit. Neither capture reports charging at that instant. Dynamic battery
voltage/discharge ADC and valid capacity change; these remain observations,
not settings to equalize.

All raw differences follow, with eMMC first. Board consumers use the pinned
Linux v6.12 [PinePhone DTS](https://github.com/torvalds/linux/blob/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi).

| PMIC register | eMMC → SD | Meaning / ownership |
| --- | --- | --- |
| `00` | `a2 → a3` | Dynamic input/source status |
| `12` | `f9 → d9` | DLDO3 analog enabled → off; Camera owns its bit |
| `13` | `ec → e8` | FLDO1 HSIC enabled → off; Camera preserves this bit |
| `18` | `0b → 1a` | DLDO4 Wi-Fi I/O, 1.8 → 3.3 V; preserve |
| `1b` | `00 → 16` | ELDO3 digital selector, 0.7 → 1.8 V, off in both; Camera normalizes |
| `21` | `bc → b6` | DCDC2 CPU supply, 1.10 → 1.04 V; preserve |
| `78` | `ea → eb` | Dynamic battery voltage ADC |
| `79` | `03 → 06` | Dynamic battery voltage ADC |
| `7c` | `13 → 0e` | Dynamic discharge ADC |
| `7d` | `0e → 01` | Dynamic discharge ADC |
| `90` | `07 → 04` | GPIO0 mode differs; LDO_IO0 off in both; existing display/touch initialization owns it |
| `92` | `07 → 03` | GPIO1/LDO_IO1 Type-C supply, off → on; no new native rail owner |
| `93` | `1a → 0b` | LDO_IO1 selector, 3.3 → 1.8 V; preserve |
| `b9` | `e0 → e2` | Dynamic valid capacity, 96 → 98 |

| MMIO address / field | eMMC → SD | Meaning / ownership |
| --- | --- | --- |
| `01c20050` CPUX/AXI | `00020302 → 00020102` | Bit 9 differs; preserve. Pinned CCU CPU-parent/AXI-divider fields and PLL match; bit 9 is not decoded into a frequency |
| `01c20060` bus gate 0 | `00004700 → 00004740` | DMA bit 6 off → on; preserve |
| `01c202c0` bus reset 0 | `00004700 → 00004740` | DMA bit 6 asserted → released; preserve |
| `01c20064` bus gate 1 | `00200001 → 00000001` | Message-box bit 21 on → off; preserve |
| `01c202c4` bus reset 1 | `00200001 → 00000001` | Message-box bit 21 released → asserted; preserve |
| `01c2086c` PD config 0 | `77777177 → 77777777` | PD2 vibration output → disabled; Camera owns PD3 instead |
| `01c20874` PD config 2 | `77711177 → 77777777` | PD18/19/20 RGB LED outputs → disabled; preserve |
| `01c2087c` PD data | `000c0000 → 00000000` | PD18/19 LED latches high → low; preserve |
| `01c208c4` PF data | `00000040 → 00000000` | Active-low PF6 SD detect; media absent → present |
| `01c208d8` PG config 0 | `77222222 → 77777777` | PG0..5 SDIO1 function 2 → disabled; future Wi-Fi |
| `01c208ec` PG drive 0 | `055555aa → 05555555` | PG0..5 drive differs; future Wi-Fi |
| `01c208f4` PG pull 0 | `00000555 → 00000000` | PG0..5 pulls differ; future Wi-Fi |

The CSI bus/reset and receiver/MCLK fields match and start gated/reset.
DE2/TCON/DSI parent clock/reset fields match and start gated/reset. Four inner
DE2 words and TCON0 DCLK remain unavailable under both loaders, rather than
being inferred as zero. MMC0/1/2 bus/reset/module fields match; MMC2 module
clock is `8100000b` in both. OTG/host/PHY0/PHY1 gates and resets match and
start disabled/asserted. APB2, TWI0/1/2, PH0..3 and RSB clock/reset/PL0..1
fields match. SDIO PG pins differ despite matching MMC1 clock fields.

## Native ownership decisions and coverage

| Native path | Verify / accept / normalize policy | Evidence and remaining boundary |
| --- | --- | --- |
| 7E18 Camera/CSI | Verify analog 2.8 V and enabled shared I/O 1.8 V; digital starts off. Adopt inherited analog, normalize owned digital/enable/mux fields, quiesce CSI/DMA before masked release | Physical eMMC owner acceptance; compiled fixtures use both captured PMIC/GPIO states and restore every owned field while preserving CPU/Wi-Fi/vibration/LED state |
| Display and touch | Existing PMIC chip-ID-gated initializer configures the shared touch rail at 3.3 V. Touch verifies LDO_IO0 enabled. TCON gate/reset use masked RMW; touch owns only TWI0 and PH0/1 | Both raw LDO_IO0 selectors match and the rail is off; native initialization handles the different off modes. Relevant display/TWI fields match. eMMC panel/touch accepted; no new display policy needed |
| MMC2 | Require supply/ownership; bounded host reset, OSC24M identification then data clock; preserve unowned bus/GPIO fields | New compiled fixtures cover both observed shared gate/reset values and the exact inherited module clock; DMA bit 6 remains intact |
| MUSB clock lease | Reject active OTG/host conflicts; acquire only OTG bit 23 and PHY0 bits 8/0 through serialized masked readback; preserve unrelated consumers and retain uncertain ownership on cleanup failure | Both captured owned prerequisites match. New compiled fixtures preserve differing DMA/MMC fields. Actual native USB enumeration remains AHV-036 |
| TWI1 sensors | Verify existing 24 MHz APB2 without retuning it; accept PH2/3 input/TWI/disabled, reject conflicting output/IRQ/reserved state; bounded serialized lease/transfer/restore | Relevant captured fields match; existing admission/failure fixtures apply. MPU samples/stock rotation retain AHV-038 hand gates |
| Battery/USB input | Read actual dynamic status through working RSB; existing reviewed input-current lease restores its owned controls | Both raw charger/input baselines match. Never normalize ADC/source/charge samples; battery UI acceptance remains separately recorded |
| Unowned CPU/DMA/message-box | Preserve CPU supply and unknown CPUX/AXI lane; keep unowned DMA/message-box bits during shared-register writes | No CPU clock or voltage change. Existing masked TCON patch preserves message-box; new MMC2/USB fixtures preserve DMA |

The compiled preservation fixtures are in [Camera](../tests/camera_gate0_test.c),
[MMC2](../tests/emmc_board_test.c) and [USB lease](../tests/usb_clock_lease_test.c).
Display's existing [TCON shared-bit patch](../integrations/nuttx/patches/0006-Preserve-A64-shared-CCU-bits-when-enabling-TCON0.patch)
preserves message-box state. These checks exercise real original drivers with
synthetic MMIO/PMIC, not a substitute claim of USB/sensor hardware operation.

Future Wi-Fi must resolve the actual board/module supply requirements before
owning DLDO4 or PG0..5; the prior schematic/DTS discrepancy remains open.
Future native USB power admission must distinguish the Type-C LDO_IO1 supply
from FLDO1's separate HSIC consumer; a successful MUSB clock lease alone does
not accept board power or enumeration. The vibration GPIO backend is not
installed: it must verify supply and idle-low PD2 ownership, set the latch low
before output, and preserve Camera PD3 and LED pins. These fields remain
untouched now. Exact 4A102 Camera bindings still use their stricter rail guard;
legacy daily eMMC Camera admission needs separate qualification under AHV-055.

The final source passes 65 CTests and 700 Python tests with no skips, using
the isolated pinned CPU dependency, plus repository audit and whitespace
checks. No additional runtime driver change follows this comparison. No new
bootloader, GPT, CPU clock/voltage, signed Apple text, OS-window or SD write
is executed. UART is released, automount restored and the phone is in SD
Jumpdrive. The broader eMMC daily-profile goal remains in progress.
