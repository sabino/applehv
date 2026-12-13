# 43. Native A64 calendar reads clear the startup clock delay

Active issue: AHV-020. The private 4A102 XNU diagnostic now initializes calendar time from the modeled A64 RTC and reaches the `disk0s1` wait within a five-second run. No root filesystem, userspace or display has booted on this partial PinePhone machine.

## Correcting the apparent graphics stall

The previous 10–30 second runs ended after an AppleMBX log line. A stopped CPU sample instead found `_idle_thread`, reading kernel memory. A filtered translation trace located `_bsd_init` inside `_IOKitInitializeTime`, waiting for the `IORTC` resource. A 71.57-second unchanged-input run established that two finite waits occur: a 30-second resource wait in `_IOKitInitializeTime`, followed by another in `AppleARMPE::getGMTTimeOfDay`. After both expire, the getter reports that the RTC did not appear, and the kernel reaches `_IOFindBSDRoot` and waits for `disk0s1`. The last MBX line did not identify the cause of the delay.

The legacy resource is not a boolean readiness marker. The private platform getter expects its value to be an `AppleARMRTC` object with a working platform-function interface. The native diagnostic below does not publish a placeholder under that name.

## Calendar implementation

The QEMU contract now maps an original, read-only A64 calendar model at `0x01f00000`. Its date and time registers follow the [Allwinner A64 manual, section 3.8.3](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf). The six-bit year uses the 1970 epoch policy documented by [Linux's RTC driver](https://github.com/torvalds/linux/blob/master/drivers/rtc/rtc-sun6i.c), giving a supported range of 1970–2033. QEMU's configured RTC clock advances the values; deterministic tests use `-rtc base=...,clock=vm`.

The original native reader in `platform/native/pinephone-xnu-a64-rtc/` reads date/time twice and retries on rollover, validates Gregorian calendar fields, and converts them to UTC seconds. Invalid or unstable reads do not return a fabricated time. Host tests cover leap dates, invalid fields and a rollover between reads. The adapter maps the A64 registers through a supplied kernel mapper, validates a read, calls the existing kernel calendar initializer, and supplies subsequent get-time reads. It uses no Apple code or fixed Apple addresses.

The private integration substitutes two platform entry bodies in a hash-pinned staged-memory copy: `_IOKitInitializeTime` runs the native bootstrap, and `_PEGetGMTTimeOfDay` uses its A64 reader. A private assembly boundary aligns the legacy caller's stack before entering EABI code. This is an explicit native calendar adaptation experiment, not a loaded IOKit RTC subclass. It does not implement time setting, alarms, power management, backup persistence or the `AppleARMRTC` resource interface.

The first staging attempt extended across the Apple-tree loader region; QEMU rejected the overlap before guest execution. The corrected 1,236-byte original module occupies unused space before the tree, inside the existing reserved kernel range. The original kernel, tree, boot arguments and card remain preserved. All binding addresses and firmware-derived substitutions stay under ignored `work/`.

## Observed result and reproduction

With QEMU RTC base `2024-02-29T12:34:56`, the five-second run printed exactly `UTC seconds=1709210096`, then `calendar initialized`, then the `disk0s1` wait. This agrees with the chosen leap-day UTC timestamp. The negative run used 2040, outside this model's supported range; the reader panicked on invalid calendar registers before reporting initialization or entering the root wait. The positive run had no Undefined Instruction exception and retained the existing 98 page-stepping Data Aborts. Their cause remains unresolved.

Build the original relocatable module independently of Apple inputs:

```sh
python3 scripts/build_pinephone_xnu_a64_rtc.py --out work/a64-rtc-build-next
python3 scripts/check_pinephone_rtc.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64
```

The private diagnostic runner now accepts `--rtc-base YYYY-MM-DDTHH:MM:SS` for repeatable UTC input, alongside `--live-uart`. It returns a failing process status if QEMU fails to start. A diagnostic invocation's success still does not mean an OS boot. The [compact evidence](../validation/pinephone-native-calendar.json) records the positive/negative runs, source hashes and longer baseline trace. The QEMU change is retained as patch 20 in the [external source pin](../integrations/README.md).

The next boot acceptance is an original MMC block-device driver publishing storage that XNU can discover. The disposable GPT fixture has no HFS root filesystem, so partition discovery must precede an actual root mount. Physical PinePhone RTC reads and all display/touch/network/modem gates remain open.

## Physical calendar correction, 7 October 2026

The owner-reported wrong date was confirmed in both Jumpdrive and native 7E18:
the A64 RTC still held January 1970. With the laptop NTP synchronized,
Jumpdrive's normal `date -u -s` and `hwclock -w -u` set UTC through the Linux
RTC driver. Read-only before/after checks preserve LOSC and both RTC recovery
records; there are no raw calendar MMIO, PMIC or storage writes.

The next guarded boot prints UTC 1791382063 (7 October 2026), followed by
`calendar initialized`; Jumpdrive after automatic recovery reads current UTC
again. This verifies the existing7E18 adapter supplies the corrected calendar
without Apple userland changes. The private localtime link originally selected
`US/Pacific`; the owner selected `America/Sao_Paulo`. Its private-data update
uses current timezone data and a rollback; CoreFoundation path compatibility
and visible clock acceptance are tracked separately.
[Physical evidence](../validation/pinephone-rtc-correction-2026-10-07.json).

The adapter still reads only. iOS setting the time does not program the RTC,
and the six-bit year policy ends in 2033. Reset persistence was measured;
retention after complete battery depletion was not tested.
