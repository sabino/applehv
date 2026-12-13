# MMC2/eMMC transport and bounded writes

`emmc_transport.{h,c}` is a separate, original C transport. It does not alter
the tested MMC0 SDSC provider. The entry point accepts register callbacks for
a **prepared** A64 MMC2 host and performs only CMD0, CMD1, CMD2, CMD3, CMD9,
CMD7, CMD13, CMD8 (MMC `SEND_EXT_CSD`) and CMD17. It selects RCA 1, verifies
transfer state, leaves the host
at one-bit bus width, requires an OCR sector-addressed card, rejects any
EXT_CSD partition access other than the user area, and bounds reads by
`EXT_CSD_SEC_CNT`. A caller-supplied calibrated delay spaces CMD1/CMD13
retries by 10 ms, up to 100 attempts. Initialization remains read-only.
An explicit write opt-in permits CMD24 only with the card cache disabled.
Advertised cache capacity alone does not prevent that opt-in. Each write
requires DATA_OVER, not-busy, CMD13 transfer-ready and byte-for-byte CMD17
readback. There is no CMD6, erase, boot-partition or RPMB API.

`emmc_board.{h,c}` now supplies a separate bounded preparation routine. Its
caller must assert exclusive MMC2 ownership, provide MMIO mapping and a
calibrated microsecond delay, and affirm that the eMMC and PC I/O supplies
are ready; the routine does not touch the PMIC. It selects PC5/6 and PC8–16
for SDC2 (preserving PC7), enables MMC2's AHB gate/reset, starts an OSC24M
module clock, resets the host and waits for its reset bits to clear within
a bounded 250 ms observation window, then changes to a calculated 400 kHz one-bit
identification clock using two bounded update-clock commands. It does not
assert the eMMC hardware-reset pin, switch bus width, issue a card command,
or write media. A failed or partial preparation leaves `prepared=0` and
requires external host reset/review before retry. The resulting host setup
is exercised by synthetic tests and the private physical MMC2 binding.
That binding retains the U-Boot supply/ownership handoff precondition;
the adapter does not independently measure the electrical supply state.

The A64 manual's SMHC2 clock register (`CCU+0x90`) defines bit 31 as gate,
bits 25:24 as source (`00` = OSC24M), bits 17:16 as predivider (`10` = /4),
and bits 3:0 as M (`0xe` = /15). Thus `0x8002000e` gives
24,000,000 / 4 / 15 = 400,000 Hz, with the host CLKCR divider cleared.
The manual says GCTRL software/FIFO reset bits self-clear; the [Linux v6.18
sunxi host](https://github.com/torvalds/linux/blob/v6.18/drivers/mmc/host/sunxi-mmc.c)
also waits for all three reset bits to clear before proceeding. The board
routine uses that completion check after the pinned U-Boot 1 ms settle.

After `EXT_CSD` identifies the card, the native nub calls
`ahv_emmc_board_set_data_clock` to select the OSC24M parent directly:
`CCU+0x90 = 0x80000000` and CLKCR divider zero yield a 24 MHz (~25 MHz)
one-bit legacy data clock. It disables the card clock, sends an update-clock
command, changes only the module-clock source/dividers, then enables the
card clock and updates again. The A64's new timing mode is fixed; its NTSR
mode bit can read zero despite a programming write. `board_prepare` programs
the sample-delay enable bit before card identification, and the later clock
switch requires that step to have succeeded. This does not switch the card
to high-speed mode or issue CMD6. A 400 kHz switch uses the same host-only
sequence. The QEMU machine stores the clock value without timing transfers,
so boot-time speed-up must be measured on hardware.

The transport caller still maps the 4 KiB controller at `0x01c11000` and
passes callbacks only after successful board preparation. Its per-register
poll limit bounds observations,
**not** elapsed hardware time; the caller's calibrated delay gives the card
at least 990 ms across a full retry window. A failed sector transfer clears
transport `ready`. If a 24 MHz transfer reports a controller error or
timeout, the nub logs one fallback, restores 400 kHz and re-identifies the
card. It retries a failed read once; an uncertain write is reported as
failed without replaying it. Other failures still take the fail-closed path.
Writes now use calibrated 100 microsecond sampling delays, with a two-second
FIFO/data delay budget and ten-second busy delay budget. Additional command
and loop overhead is not included. These budgets require the physical
24 MHz timebase correction described in [chapter 80](../../../docs/80-pinephone-clock-and-storage-reliability.md).
An enabled card cache remains unsupported. The legacy nub connects this
transport through an explicit MMC2 controller profile and bounded LBA range.
Its separate ordering ledger makes sync wait for previously accepted writes
outside the queue lock, propagate failures, and reject a self-deadlocking
completion-worker wait. Writable bindings must provide current-thread and
yielding-sleep callbacks. Host tests cover that ordering; full physical
filesystem persistence is a separate acceptance gate.

Primary reference contracts:

- [Linux A64 device tree](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi): MMC2 address, clocks, reset and pins.
- [Linux PinePhone device tree](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi): non-removable, eight-bit eMMC wiring and supply.
- [Linux MMC core](https://github.com/torvalds/linux/blob/v6.18/drivers/mmc/core/mmc.c): CMD1, RCA, EXT_CSD capacity and sector addressing.
- [Linux MMC protocol definitions](https://github.com/torvalds/linux/blob/v6.18/include/linux/mmc/mmc.h): command identities and R1 status bits.
- [Linux sunxi MMC host](https://github.com/torvalds/linux/blob/v6.18/drivers/mmc/host/sunxi-mmc.c): command, response, PIO and error/status sequencing.
- Locally pinned U-Boot v2026.01 `work/pinephone-fel-spl-001/u-boot-2026/drivers/mmc/sunxi_mmc.{c,h}` for register/status cross-check. Its GPL code is not copied into this MIT module.
- [Allwinner A64 manual rev 1.1](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf), pin multiplexing and CCU/MMC2 register descriptions, cross-checked against the pinned U-Boot `board/sunxi/board.c:mmc_pinmux_setup` and `drivers/mmc/sunxi_mmc.c:mmc_config_clock`.

The partial PinePhone QEMU machine now models MMC0/SD and selected MMC2/eMMC,
CCU and PIO behavior. It does not reproduce all electrical/timing effects.
Physical XNU reaches root read-only mount, writable data mount and launchd
`BOOT_TIME`. A separate one-sector CMD24 experiment survives reboot and
restores its original contents. Guest-file write, sync, watchdog reboot and
fresh-process readback pass on a clean disposable QEMU data volume. The
phone keeps root outside the writable interval; the 24 MHz phone bundle is
staged but its physical clock run has not happened. Verified recovery
copies of both HFS volumes are retained. See [the MMC2 record](../../../docs/76-pinephone-mmc2-emmc.md)
and [current acceptance gates](../../../docs/80-pinephone-clock-and-storage-reliability.md).
