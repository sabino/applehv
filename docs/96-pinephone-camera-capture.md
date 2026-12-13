# 96. PinePhone rear-camera capture into reserved DRAM

AHV-028 passes physical capture acceptance on 1 October 2026: the rear
OV5640 supplies one 640×480 UYVY frame through A64 CSI into reserved DRAM.
UART records nonconstant luma, CRC32, intact guards and restored camera state;
clean reboot and all eight storage hashes pass. The one-shot thread-call
probe supplies no image to a display or application.

## Physical acceptance

The accepted run uses 24 MHz MCLK, 300 MHz CSI and a 301-setting,
source-attributed sensor plan. Its UART records:

```text
AppleHV camera capture: address=3c id=5640 error=0 capture_error=0 stage=5 fd=1 status=00000002 waited_ticks=744741 sensor_writes=302 failed_reg=0000 csi_hz=300000000 vs=2 fd_events=2 startup_fd=1
AppleHV camera frame: width=640 height=480 stride=1280 format=UYVY crc32=12e2553c samples=307200 min=2 max=6 mean_milli=3982 unchanged_rows=0 accepted=1
AppleHV camera histogram: 307200 0 0 0 0 0 0 0
AppleHV camera restore: csi=1 idle=1 standby=1 guards=1 power=1 csi_error=0 power_error=0 pmic_before=0b/15/16/d9/e8 pmic_after=0b/15/16/d9/e8
```

The first FD is discarded; the later FD arrives after 744,741 counter ticks
(31.031 ms at 24 MHz). Both DMA ownership transitions pass and FIFO0 reads
`06400400`. All 480 visible rows differ from the initial `a5` poison. The
first frame is very dark: all 307,200 luma samples occupy histogram bin
0..31, but their range is 2..6. This establishes a nonconstant DMA frame,
not useful exposure, calibrated color or recognizable scene content. The
sensor test pattern is disabled. Exposure settling and image quality remain
unmeasured; no pixels were displayed or converted.

UART records no panic or write opt-in, followed by BSD/Mach reboot and
Jumpdrive recovery. The bounded run completes in 48.71 seconds. Full hashes
of N45 root/data, M68 root/data, both GPT copies, SD boot and AHVBOOT match
before and after the read-only interval. Both HFS data-volume attribute
words remain `80000100`; no data copy or restoration was performed.
The original HOME profile is restored afterward by verified FAT directory
renames, outside that interval. All 14 HOME files, 14 capture-profile files
and the N45 boot files are verified, and the seven protected-volume hashes
match again. The SD default remains `D`, both recovery gadget LUNs are
read-only, and the phone is left in Jumpdrive recovery with host volumes
unmounted. The capture profile and rollback copies are retained.

The final source passes **38 CTests, 463 Python tests and the repository
audit**. Its exact staged profile passes the QEMU boot/reboot gate with a
read-only backend and unchanged full logical-disk hash; QEMU does not model
the sensor or CSI DMA. [Compact evidence](../validation/pinephone-camera-capture-2026-10-01.json)
records the source/probe/plan hashes, UART excerpt and protected-volume hashes.
Raw UART, primary-source snapshots, build/stage/recovery reports and private
payloads remain in ignored `work/camera-capture-20261001-001/`.

## Source-backed sensor and receiver programming

The [mainline OV5640 driver](https://github.com/torvalds/linux/blob/v6.12/drivers/media/i2c/ov5640.c)
defines the init and low-resolution tables, DVP VGA timing, PLL selection,
format setup and stream control. The private input retains the 219-entry
`ov5640_init_setting` and 28-entry `ov5640_setting_low_res`, with their GPL
attribution. The DVP loader skips the table's `3008=02` power-up entry;
`3008=42` remains in force until CSI is armed. Its final 300 ms table delay
is retained. These tables are private build inputs, not copied into the MIT
source tree. The original executor accepts an attributed JSON plan using
`scripts/build_pinephone_camera_probe.py --plan <private-plan.json>`.

VGA DVP uses an analog crop `(0,4,2624,1944)`, ISP offset `(16,6)`, output
640x480, HTS 1896 and VTS 1080. The source's 30 fps calculation requests a
122,860,800 Hz byte PCLK for 16-bit YUV on an 8-bit parallel port. With the
established 24 MHz MCLK, its search chooses predivider 3, multiplier 123,
system divider 2, root divider 2, bit divider 2 and PCLK divider 1: VCO
984 MHz and byte PCLK 123 MHz. Registers `3034[3:0]=8`, `3035=20`,
`3036=7b`, `3037[4:0]=13`, and `3108[5:0]=01` follow
`ov5640_restore_mode` and `ov5640_set_dvp_pclk`. The mode tables do not
replace those PLL fields. Auto exposure/gain are disabled during mode
changes, restored afterward, and source-derived AE and banding settings
are applied. UYVY is `4300=3f,501f=00`; YUYV is `4300=30,501f=00`.

`ov5640_set_framefmt` clears JPEG mode with `3821[5]=0`,
`3002[4:2]=111` and `3006[5,3]=0`. `ov5640_set_power_dvp` uses
`4730=00`, `300e=18`, `3017=7f`, `3018=fc`. The reviewed Jumpdrive
endpoint specifies high HREF, low VSYNC and rising-edge PCLK, producing
`4740=23`. Test pattern `503d[7]` is cleared and checked. Output size
and format are read back before capture. The reset address remains `3c`;
`3100` writes are forbidden and the front sensor stays in reset. Wiring,
power and open-drain reset sequencing remain the [Gate 0 contract](94-pinephone-camera-gate0.md).
The [libmegapixels board configuration](https://gitlab.com/megapixels-org/libmegapixels/-/blob/master/config/pine64,pinephone.conf)
identifies the rear OV5640 and sun6i CSI pipeline; it does not establish
success of this native driver.

The [A64 device tree](https://github.com/torvalds/linux/blob/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi)
places CSI at `01cb0000`, SPI 84, with bus/module/RAM clocks and a reset.
The [A64 CCU driver](https://github.com/torvalds/linux/blob/v6.12/drivers/clk/sunxi-ng/ccu-sun50i-a64.c)
defines bus gate `64[8]`, RAM gate `100[1]`, module clock `134[31]`
with parent/divider fields, and reset release `2c4[8]`. Its A64 CSI rate
is 300 MHz. The native code requires the existing locked, enabled
600 MHz PLL-periph0 and divides by two using `134` mask `870f0000`,
value `80010000`; it never retunes the shared PLL. Gate 0's lower MCLK
fields are preserved. The [A64 pin driver](https://github.com/torvalds/linux/blob/v6.12/drivers/pinctrl/sunxi/pinctrl-sun50i-a64.c)
assigns CSI function 2 to PE0, PE2/3 and PE4..11, retaining PE1 MCLK and
PE12/13 SCCB.

The [sun6i bridge](https://github.com/torvalds/linux/blob/v6.12/drivers/media/platform/sunxi/sun6i-csi/sun6i_csi_bridge.c)
and [capture implementation](https://github.com/torvalds/linux/blob/v6.12/drivers/media/platform/sunxi/sun6i-csi/sun6i_csi_capture.c)
use RAW8 input/output to preserve packed YUV bytes. Their geometry path
doubles horizontal size for this case. Register encodings follow the
[sun6i definitions](https://github.com/torvalds/linux/blob/v6.12/drivers/media/platform/sunxi/sun6i-csi/sun6i_csi_reg.h):

| CSI offset | One-shot VGA UYVY value | Meaning |
| --- | --- | --- |
| `04` | `00050000` | Parallel, progressive, 8-bit; low VSYNC, high HREF, rising PCLK |
| `44` | `00000a00` | RAW8 input/output, either field; UYVY sequence |
| `4c` | `0` | No scale |
| `50/58/60` | `(59001000 - 40000000) >> 2 = 06400400` | MBUS word addresses; only FIFO0 is used for packed RAW8 |
| `80` | `05000000` | 1280 byte samples per line |
| `84` | `01e00000` | 480 lines |
| `88` | `00000500` | 1280 byte stride |
| `70` | `0` | No CSI interrupt enabled; bounded status poll |
| `74` | W1C `ff` before/after | Stale status clear; FD bit 1, error/overflow mask `7c` |
| `00/08` | Bit 0 / bit 1 | Enable CSI and video capture, before sensor stream `3008=02` |

CPU physical and CSI DMA addresses differ. The [global MBUS notifier](https://github.com/torvalds/linux/blob/v6.12/drivers/soc/sunxi/sunxi_mbus.c)
explicitly matches `allwinner,sun50i-a64-csi` and installs
`dma_direct_set_offset(dev, PHYS_OFFSET, 0, SZ_4G)` for devices lacking
an interconnect description. CSI being a sibling of the MBUS DT node does
not imply identity translation. The [A64 MBUS range](https://github.com/torvalds/linux/blob/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi)
maps CPU DRAM base `40000000` to bus zero. Thus frame PA `59001000`
is bus `19001000`, encoded into FIFO registers as `06400400`.
The first four failed attempts used the unadjusted word address `16400400`;
the intended buffer stayed completely poisoned even after a regular FD
and explicit cache synchronization. All were rejected. Their logs and
full before/after protected-volume hashes are retained privately. The
receiver's raw status/statistics fields are diagnostic values, not proof
of a completed DMA frame.

The poll has a two-second physical-counter bound and an iteration bound
for a stopped counter. Mainline increments its FD sequence counter before
processing VS; it promotes pending/current buffers at VS and returns a
buffer only at a later sync. The native poll acknowledges the first FD as
startup, even if its VS appeared in a separate status read, and requires
an observed VS before accepting a later FD. Two early physical attempts
stopped on an empty startup transition after only 6987/6996 ticks. Two more
ignored the first FD and waited about 744,740 ticks (31 ms), still using the
wrong MBUS address described above. All four returned flat-buffer error
`-27`, with all 480 rows poisoned and `accepted=0`. The host regression covers combined VS+FD and
VS followed by FD in separate reads. UART counts VS, FD and startup events.
On completion or failure, it stops capture and
streaming, verifies standby, waits at most 10 ms for idle, restores CSI
configuration and owned CCU/pad fields, then Gate 0 restores reset,
power and MCLK. A live sensor is rejected before changes: AVDD/DVDD must
initially be off. Return to the initial unpowered/reset state restores the
sensor state; this does not claim a snapshot of every live sensor register.
W1C status is acknowledged rather than recreated. A restoration failure
overrides capture success.

The scratch reservation is `[59000000,59100000)`, frame at `59001000`
with 614,400 bytes and two 4096-byte `a5` guards. It is outside the actual
XNU allocator arena `[50000000,57400000)`, physical scanout, legacy
scanout windows and graphics pool `[58000000,58c00000)`. The private
profile checks those ranges with the public memory-layout validator.
The existing privileged mapping helper requests the same Device mapping
used by the native display. The entire reservation starts poisoned. The
receiver also uses an explicit DMA ownership callback: after poisoning,
clean+invalidate every aligned 64-byte line of this exclusive reservation
to PoC; after stopping/idle/restoring CSI, invalidate without cleaning before
CPU statistics and guard reads. DSB SY brackets each pass. MIDR must be A53
and CTR must report 64-byte minimum data lines. The CP15 operations follow
[Arm's A53 TRM](https://documentation-service.arm.com/static/6040c321ee937942ba301626)
and [mainline ARM DMA range maintenance](https://github.com/torvalds/linux/blob/v6.12/arch/arm/mm/cache-v7.S).
This closes a memory-visibility gap without assuming the private mapper's
cache attributes. UART records both ownership transitions plus armed
receiver readbacks and the final capture/FIFO/PCLK status. No status bit alone
establishes a successful DMA capture.

Acceptance requires frame-done, no overflow, intact guards, changed rows
and nonconstant luma. UART reports visible-byte CRC32/IEEE, dimensions,
stride, format, min/max, mean multiplied by 1000, sample count and eight
32-level histogram bins. Padding is excluded from statistics/checksum.
Flat/zero data is a failed capture even if a status bit appeared.

Synthetic C tests verify both byte orders, independently checked CRC and
histogram arithmetic, masked register writes, VGA/QVGA geometry, start
ordering, timeout including a stopped counter, overflow, poison/guard
checks, sensor errors, busy receiver rejection, DMA ownership ordering/failure and restoration failure.
The ARM cross-build checks placement, attribution, forbidden reset-address
changes, standby-only plans, unresolved symbols and both actual CP15 range-operation encodings. These are host checks,
not physical camera evidence. QEMU does not model the OV5640 or CSI frame
DMA; its gate validates bounded probe failure, boot/reboot and read-only
storage only.

The trial's existing MMC bindings set `writes_enabled=0`, report the whole
guest disk write-protected, reject writes, and never arm eMMC user writes.
Read-only means unchanged bytes throughout the run; post-run data
restoration is not an acceptable substitute. Stage/restore operations use
the reviewed boot-profile procedure outside the read-only guest trial.
Full N45/M68 root/data and both GPT hashes must match after clean recovery.
The Camera app and the [future queue bridge](95-m68ap-camera-interface-map.md)
remain outside this issue.
