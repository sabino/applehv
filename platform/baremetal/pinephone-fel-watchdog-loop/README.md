# PinePhone A64 FEL watchdog recovery targets

These original raw AArch64 payloads are for a bounded `sunxi-fel reset64`
watchdog experiment after the returning SPL has initialized DRAM. Both link at
`0x43000000`, use no stack, and loop indefinitely. Neither arms or feeds the
watchdog. The host must upload and read back the binary, arm the A64 watchdog,
then transfer control. A USB return to FEL requires a whole-system reset through
the separately staged SD FEL-entry stub; an ordinary exit from `reset64` alone
does not establish that either payload ran.

- `loop.S`: exactly `wfe; b` back to `wfe`; eight bytes. It has no MMIO or
  visible output. This isolates whether an armed watchdog survives the RMR
  transition used by `reset64`.
- `marker.S`: sets only the PD18/19/20 function nibbles to GPIO output, turns
  off red/green and turns on blue PD20, then loops at `wfe`. It keeps blue on
  until reset, providing a separate sign that the AArch64 entry executed. Its
  GPIO sequence matches the already physically exercised AArch32 probe in
  `platform/baremetal/pinephone-fel-probe/probe.S`. Pin mapping and polarity
  come from the pinned [PinePhone device tree](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi)
  and the [A64 user manual](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf).

Builds are host-only and refuse existing output directories:

```sh
python3 scripts/build_pinephone_fel_watchdog_loop.py --out work/watchdog-loop-new
python3 scripts/build_pinephone_fel_watchdog_marker.py --out work/watchdog-marker-new
python3 -m unittest tests.test_pinephone_fel_watchdog_loop tests.test_pinephone_fel_watchdog_marker
```

Each builder emits a raw `.bin`, linked ELF, disassembly, and manifest with
binary/source hashes. `0x43000000` was confirmed as a writable 4 KiB DRAM page
after the pinned SPL returned in `work/pinephone-fel-dram-001/report.json`;
neither payload initializes DRAM. The marker is optional because its GPIO
changes can complicate interpretation of a watchdog-only recovery result.
