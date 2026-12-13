# Daily profiles prepared offline, 7 October 2026

AHV-055. Root owns hardware and final integration. This preparation writes only
new ignored `work/daily-profiles-20261007-001/` files and this draft. No phone,
UART, SSH, automount, live FAT, SD, bootloader, GPT or protected OS-region access
occurs here. The daily candidates are **not installed or accepted as production**.
No Apple userland text or signing checks change.

## Accepted inputs and candidates

The committed records in [116](../116-owner-feedback-and-profile-recovery.md),
[117](../117-trial-boot-watchdog.md), [119](../119-pinephone-emmc-boot.md) and
[120](../120-pinephone-firmware-handoff.md) distinguish owner-accepted volatile
hand trials from production promotion. Battery, enlarged RAM and the corrected
7E18 inherited-rail Camera candidate have owner acceptance. The older M68/N45
manual-input/halt hand trials also pass, but their daily eMMC combinations still
need their separate acceptance.

The outputs are full boot-file directories:

| Candidate | Manifest SHA-256 | Change from retained production preparation |
| --- | --- | --- |
| `work/daily-profiles-20261007-001/iphone313-daily3` | `74ca0efa9bfe785ce455713cc9a5179ec2d499d32e483f72ab6ee2a41e45f8be` | Owner-accepted Camera adoption binary and its same-address input calls |
| `work/daily-profiles-20261007-001/m68ap-daily3` | `4f267c59cd49f9c95d952b0b681622e8727eb7b1d586124c7814edd802e03115` | Verified rail adoption and bounded RSB exclusion, manual Camera, rebound cleanup/HALT call |
| `work/daily-profiles-20261007-001/n45ap-daily3` | `c35b306632b49b7b98e46d8178d67ff780e952637b6ed44d54b745a61f0814b2` | Boot-file paths/guards only; accepted prepared payloads remain identical |

Every directory has a complete hash/size manifest and guarded `cmd`/`scr`.
The composer checks every parent input and each old load/size/CRC triplet before
refreshing it. All three normal handoffs mask only WDOG0's enable bit off,
verify the write and clear the RTC route. No early boot arm, elapsed runtime
watchdog or Camera replay is installed. The separately approved drained-reset
fallback remains in the retained native code.

7E18 derives from `work/emmc-boot-20261006-001/iphone313-emmc-production2`
(manifest `e59bc0ce9a4674c6a8ef1af0cdd66cb31001af3f69c3c609360ed7c2eb272ab8`).
Its kernel and initializer are unchanged. The enlarged allocator frontier stays
`0x50900000`, input/Camera slots remain 64 KiB each and the USB slot remains
128 KiB. The adopted Camera is the hand-accepted `camera-adopt1` binary,
32,180 bytes, SHA `1539b8129a2d0efad112b46c672a4331171d6fb1fadbd43a1093148f7c5ca2e3`.
Input SHA is `c87a9c4d532d7238496e5be4ab4c87d16c446eaec96541543b7ad6e7ccc867d5`;
its existing entries do not move. Kernel JPEG, six-entry queue, orientation,
activation, touch, battery and accepted writable-data policy remain present.

M68 derives from `m68ap-emmc-production1` (manifest
`52508140dfae564157a1227dd0812bbb0c711dceefeb8536774428d56d6eb658`).
The accepted original Camera source tree and report first reproduce both the
31,896-byte historical module and 30,328-byte manual module byte-for-byte.
Then a **private source copy** uses today's original shared power code/header,
selects `AHV_CAMERA_ADOPT_ANALOG` in its exact M68 backend, separates operation
failure from cleanup failure, and shares the already accepted bounded CPU0 RSB
interrupt exclusion. A small existing-style `__aeabi_memclr` helper satisfies
the compiler's enlarged-result initialization. No replay object is linked.
Enabled analog must already select 2.8 V, digital must start off and enabled
shared I/O must select 1.8 V; conflicting live voltages refuse writes.
Cleanup restores only owned masks and retains failed ownership for retry.

The M68 Camera is 30,536 bytes, SHA
`6868588cccfa145823cad5213b49a597ed57e30280924c2aba6016e0b1a7d992`.
Its entry moves to `0xc06b8ad8`; BSD cleanup moves to `0xc06b89e0`.
The existing audio probe branch and timer cleanup pointer are guarded and
rebound. The admitted 900-byte halt helper is first rebuilt identically, then
relinked with this exact new Camera address; its own entry/bridge location
does not move. Other timer bytes, including the three omitted production
watchdog arm stores, remain unchanged. Kernel is unchanged.

N45 derives from `n45ap-emmc-production1` (manifest
`8f4174f13b6e1759bc1104d6e3128a0b250fd6725b243204a2eaec0863a9333d`).
It has no native Camera module; no rail-policy change is needed. Its prepared
halt helper and production timer remain identical.

## Executed checks and receipts

Commands executed from `applehv/`, writing fresh directories only:

```sh
python3 work/daily-profiles-20261007-001/build_m68_camera_adopt.py
python3 work/daily-profiles-20261007-001/build_daily_profiles.py
python3 work/daily-profiles-20261007-001/test_m68_rsb_cpu.py
python3 work/daily-profiles-20261007-001/check_daily_router_fixture.py
python3 work/daily-profiles-20261007-001/run_m68_daily_qemu.py
```

The original-source preservation fixture executes the exact power code compiled
into the new M68 module against both captured loader states, wrong live
voltages, digital-already-on, transfer failures and rollback failures.
It passes `CAMERA_GATE0_SYNTHETIC_PASS`. Twelve Unicorn 2.1.4 fixtures execute
the compiled M68 RSB helper for read/write, no mapping, busy controller,
timeout and error status, with IRQs initially masked and unmasked. Every MMIO
store occurs with IRQs excluded; every return restores the incoming control
mask and preserves r9. The pinned dependency/provenance is reused from
`work/emmc-boot-20261006-001/handoff-testdeps2`.

The original router builder and stager execute against private regular-file
FAT fixtures and preserved Jumpdrive assets. The all-three daily route passes
dry-run validation, every fixture byte stays unchanged, and a deliberately
modified private profile is refused. The generated router uses only eMMC
paths and RTC records; it adds no AHVONCE or SD write. The prepared router
bundle is `daily-router-candidate1`, SHA of script
`5ed8292dd9d622509d853e9b7daf3965550904556d2069ed2d2cffd5fd66973b`.
It is a root-review candidate, not a production router installation.

The scoped M68 QEMU run passes: BSD root at 0.92 seconds, stock launchd
`BOOT_TIME` at 18.17, manual-input marker at 19.92, display client at 33.30,
reboot token at 140.06 and stock `MACH Reboot` at 146.85. QEMU exits zero;
there is no panic or replay marker. Both logical-window hashes are
`c6b2ecfc31b277373fbcb2bcdafe1e298e4fa501102cfd8829e25f84f8f73c32`,
and the source size/mtime stay unchanged. This is this new M68 run's result;
it does not repair or relabel another run's missing `BOOT_TIME`.
Its read-only backing
card uses the accepted logical window; volatile storage, modeled device
tree and inactive trial-timer adapter remain explicit QEMU fixtures. Only
the new Camera audio payload and the two owned production-timer ranges are
substituted. It does not execute the phone initializer or prove real Camera,
production watchdog-off or Power-slider cutoff. The first launch could not
create a Unix socket inside the sandbox and executed no guest; the retry uses
the approved local-socket capability.

Authoritative private receipts:

- `daily-build-report.json`: three exact candidates and parent preservation.
- `m68-camera-adopt3/report.json`, `commands.json`: source graph, baseline
  rebuilds, module sizes/entries and shared policy compilation.
- `m68-rsb-cpu-report.json`: twelve actual compiled ARM fixture results.
- `daily-router-fixture-report.json`: dry run and stale-profile rejection.
- `m68-qemu2/report.json`, `uart0.txt`, `command.json`: QEMU scope and markers.

No tracked runtime source changes were necessary. Parent integration should
run the combined current-tree `make test`, repository audit and whitespace
check once after its USB edits and this draft settle. These offline results
do not replace the physical gates. Existing accepted artifacts and rollback
images remain untouched; disk free space remains above 100 GB.
After these offline checks, `df -B1` reports 213,657,268,224 bytes available
(78% used). This includes other agents' concurrent work and is a point-in-time
host observation, not a per-task disk accounting claim.

## Root staging and owner gates

Root may wrap these exact payloads in isolated COW trial siblings using its
early watchdog, RTC T/F route and **120-second finite unattended lease**.
Never run a watchdog-off daily profile unattended as a substitute for that
trial. Keep continuous UART during all hand tests and separate each run with
the full read-only protected recovery. The final normal menu router and
production entries should be installed only after root's per-profile gates.

Add these remaining hand checks to OWNER-TODO:

1. 7E18 daily menu: unlock/touch, battery and charging; preview, shutter,
   thumbnail and Photos; complete Power-slider cutoff; ordinary restart to
   the visible selector. Confirm a new photo survives an owner-supervised
   writable-data reboot, separate from the earlier RAM-only hand acceptance.
2. M68 daily menu: stay locked beyond the old sixty-second replay point;
   battery/charging; open Camera manually and check preview/photo; full
   Power-slider cutoff and ordinary restart to selector. This is the first
   eMMC rail-adoption Camera hand gate for 4A102.
3. N45 daily menu: normal lock/home/touch, battery/charging, complete
   Power-slider cutoff and ordinary restart to selector. There is no native
   Camera provider to accept in this profile.

The recovery SD override and protected OS windows must remain preserved.
No new partition, bootloader, clock, voltage or live root/data change is part
of this preparation.

## Frozen bounded COW siblings

Root-requested offline trial siblings are now prepared and independently
checked. Use only these final `cow1204` directories; earlier private attempts
are retained diagnostics. No router, staging, hardware, UART or automount
operation occurred during this preparation.

| Trial directory under `work/daily-profiles-20261007-001/` | Manifest SHA-256 |
| --- | --- |
| `iphone313-daily3-cow1204` | `50cafcf374dee4c4a5357d43a0a5cb5f716330654f4c966f0dfeb4a92665e4f7` |
| `m68ap-daily3-cow1204` | `79316e249e579b5d47a9f5c7fa9346b46be8eb6bf0c7b5050d60e8356949b1b5` |
| `n45ap-daily3-cow1204` | `a5b2f50312159c42a47e8d1099b9941708a1ab2bfbf875ba6a95c41ee5f1a0c6` |

Each full boot-file directory has the exact-build 16-second initializer WDOG0,
the kernel timer's **120-second finite unattended lease**, 32 MiB RAM COW at
`0x5a000000`, and verified RTC F recovery `0x5ab946a5` before `booti`. Every
load uses explicit eMMC `mmc 1:3`, file size and CRC guards. The three daily3
production parents and their watchdog-off files remain byte-identical.
The separate drained-reset fallback stays present; no replay or old timed
BSD reboot is enabled. These trials do not persist photographs.

7E18 and M68 keep their exact daily3 kernels. Their accepted COW storage
providers differ only in the two private COW address/length constants.
7E18 has four inherited post-load policy configuration words; their actual
RAM hash is recorded separately from the loaded file hash and a final whole
policy-RAM CRC is checked. All Camera/input/activation/display payloads remain
identical to daily3.

N45 reuses its accepted, original COW provider because its daily storage image
is the older physical-write provider. Its existing **724-byte** halt adapter
changes only the authoritative drain word, and five timer caller words follow
that same accepted provider. The only kernel change is the accepted read-only
policy stub branch at `0xc045a7a8`. The existing halt source/rebuild receipts
and original COW source receipt are pinned and verified; no new ABI is guessed.
All other N45 daily payloads remain identical.

The legacy watchdog builder receives its exact historically admitted timer
image, retaining the full table hash guard. Only the resulting original
watchdog slot and timer/IRQ branch bytes are transplanted onto the newer daily
timer, with empty-slot and original callable/branch checks. The newer M68
Camera cleanup/HALT calls and the production timer's three omitted arm stores
stay intact. 7E18 is directly admitted by its existing guarded module prefix.

Executed from `applehv/`:

```sh
python3 work/daily-profiles-20261007-001/build_daily_cow_trials.py
python3 work/daily-profiles-20261007-001/check_daily_cow_trials.py
```

The independent checker verifies every file and final RAM hash, all load/size/
CRC triplets, exact initializer/timer/IRQ targets, finite lease build flags,
permitted watchdog/COW byte changes and unchanged daily parent manifests.
Receipts are `daily-cow120-build-report.json` (SHA
`4fdb478ddd1cd51257e3d1408d86af48bbeacdd2e996d3dc87c51b1583b397cd`)
and `daily-cow120-check-report.json`, plus each
`*-daily3-watchdog1204/report.json`. The build and check helper hashes are
recorded in the check receipt. This proves offline composition only; the
automatic recovery and owner gates above still require root's captured runs.
The latest host `df -B1` observation during this preparation is
210,455,498,752 bytes available (79% used), including concurrent agents' work.

## eMMC trial layout copies

Fresh trial copies under `work/emmc-boot-20261006-001/` are now frozen. Only
guarded directory paths, their deterministic command/script encodings and
manifest metadata changed from the three `cow1204` parents. Each manifest
has `unattended: true`. All loaded payloads, final RAM hashes, configuration
word guards and size/CRC guards remain identical, apart from the new paths.
The 16-second early watchdog, 120-second finite kernel lease, 32 MiB RAM COW
and RTC F recovery remain in place. All six original COW/production parents
and their complete boot-file hashes were independently checked unchanged.

| Directory | Manifest SHA-256 |
| --- | --- |
| `iphone313-emmc-daily-cow1` | `0610535db7d02493dd34d3892cd7fee15b23dfbbf024d2adda436e9a3d868613` |
| `m68ap-emmc-daily-cow1` | `84921c1c367a5f35d6b0eb1255383520eea4aa1f9ca626e96629a7e4a9bd0597` |
| `n45ap-emmc-daily-cow1` | `daf580a358524cb85f3341510a3605b27d0c00f5e7d86557fdd3a9f39d5c74fc` |

The first prepared router is `candidate-daily-iphone313-cow1`, built through
`build_pinephone_emmc_boot.build` using the retained `candidate11` selector,
the verified original Jumpdrive backup and the normal menu scripts/current
router from `recovery-usb-publish8/fat-files`. Its candidate report SHA-256 is
`fd24b3ed6fc20013bca5de2bde208217ae0ff43f30efb941b83586c74194fe5c`.
The router SHA-256 is
`41ab988cfd764754aaa6e424d36f587645561d7f2e8ecb1ad5da2c9e0b27d208`;
its required prior router SHA-256 is
`b1ee5b2ebeccd83a3a641efe665e29a30c71cfa683f5e9f6bca588de15ab5c7a`.
Normal menu profiles are unchanged; the automation T route consumes the
record and arms F before sourcing this trial. No AHVONCE is used.

Executed offline from `applehv/`:

```sh
python3 work/emmc-boot-20261006-001/prepare_daily_emmc_cow1.py
python3 work/emmc-boot-20261006-001/check_daily_emmc_cow1.py
```

The host fixture's dry run wrote nothing; publication and explicit rollback
restored all 354 files exactly. The independent checker additionally verified
the restored tree against every original recovery file and copied trial file,
all 14/12/12 load guards and exact watchdog entry/IRQ targets. Receipts are
`daily-emmc-cow1-build-report.json` (SHA-256
`6291ed4217e88319c84419b865808093868a785aa026b7ddeabcfb8c4cfbc8e6`)
and `daily-emmc-cow1-check-report.json` (SHA-256
`be7d9dcd8421f59797a0f3575bb3b593bfb3ee368e8cf4f9d610a537d1a9a181`).
This is offline preparation only: no shared scripts, phone/UART, device,
router, protected OS bytes or production menu promotion were changed.

## Sequential legacy trial routers

The next two offline bundles retain all normal production aliases and their
exact scripts. They change only the automated RTC T trial selection; all
three trial profile directories and the earlier 7E18 candidate remain
unchanged. Root must take its fresh protected recovery before each stage.

| Bundle under `work/emmc-boot-20261006-001/` | Required prior router | New router |
| --- | --- | --- |
| `candidate-daily-m68-cow1` | `41ab988cfd764754aaa6e424d36f587645561d7f2e8ecb1ad5da2c9e0b27d208` | `7b621cf2643bdca748bf7bdbb7c5ba85750b9d63f2d426728333d4cbefbd2db5` |
| `candidate-daily-n45-cow1` | `7b621cf2643bdca748bf7bdbb7c5ba85750b9d63f2d426728333d4cbefbd2db5` | `6669fafe56255143e9d74e246cd34d07848538e2bcd12919289b1d0241a52c97` |

Candidate report hashes are respectively
`3147fc287e2538b0f338680a9f5634af286e7634a12bc33201050919af61eded`
and `fe8cd1fe1be5370b74a663badab13b1980122423eb50176825ba078ebc3b36b3`.
The source is the exact staged 7E18 candidate plus `recovery-usb-publish8`
and the immutable copied trial profiles. Both a preparation fixture and an
independent fixture passed the complete 7E18→M68→N45 publication/rollback
chain. Each individual dry run wrote nothing, and every rollback restored
all 384 files exactly. Complete before/published/restored file sizes and
SHA-256 sets are retained in each
`candidate-daily-*-cow1-independent-host-hashes2.json`; the final chain also
returns to its original host tree. No hardware or live router was accessed.

Executed offline:

```sh
python3 work/emmc-boot-20261006-001/prepare_daily_legacy_chain1.py
python3 work/emmc-boot-20261006-001/check_daily_legacy_chain1.py
python3 work/emmc-boot-20261006-001/record_daily_legacy_uart_criteria1.py
```

The independent chain receipt is `daily-legacy-chain1-check-report.json`,
SHA-256 `2d76864cd7349f8c0fcaff4ede35a2a7f44485d29452a8fb32e13ec26bdff3a7`.
The hash-verified baseline UART criteria receipt is
`daily-legacy-uart-criteria1.json`, SHA-256
`d6ca6b4badadd94ff6cef884ac2daffd1f5df106234565ef18265e9ced8f2d4c`.
Its preserved physical source logs are `m68-window3/uart-live.raw` (SHA-256
`c895e1ebc02690e8365bb173754ba67d3cc52ed7ce83580ee740761d41f06c5e`)
and `n45-window1/uart-live.raw` (SHA-256
`4d6b846fac040a877ea0cf617e1bc4be63d3114f019c7b986dd6a235fb473e65`)
under `work/queued-candidates-20261006-001/`.

Both accepted baselines show `BSD root: disk0s1, major 14, minor 1`, stock
launchd `BOOT_TIME`, `IOMobileFramebufferUserClient::attach(AppleH1CLCD)`,
`AppleHV display: claimed graphics console`, then a new source descriptor
at `source frame=3` and advancing `present sequence` output. The initial
logo/default surface alone does not establish a normal user client. The
stock touch gate becomes `registered=1 enabled=1 ... flags=00000005`.
Battery publishes `PinePhoneBattery` and successful `published=1` samples
with valid capacity and telemetry. Require capacity in 0–100, `present=1`
and the actual source state; `charging=1` is conditional on real charging,
not a constant requirement.

M68 additionally logs `AppleHV camera UI: manual input only`. Its exact
manifest has no replay, but the owner's stay-locked/manual Camera and
battery-icon checks remain distinct visual gates. N45 has no native Camera
module or Camera-publication gate. Prior supervised shutdown logs contain
`CPU halted` and `AppleHV 4A102 halt: storage drain=0`; physical cutoff still
requires owner observation. Those halt markers are not required for an
unattended finite-lease watchdog recovery.

The frozen legacy watchdog glue still prints `cutoff=off`. This inherited
diagnostic does not describe the independently verified finite 120-second
IRQ lease in these trial binaries. Keep the binaries immutable and assess
the lease from their recorded build flags/targets and actual bounded
recovery, rather than interpreting that stale string as a disabled lease.

## Legacy chain after USB transport4

The earlier `cow1` chain remains immutable but its M68 preimage is stale after
root's USB transport4 publication. New `candidate-daily-m68-cow2` and
`candidate-daily-n45-cow2` bundles are prepared offline against the actual
`stage-usb-transport4/report.json` (SHA-256
`348ec76ad515964eee760e02017c2dbe7cb9b68178796518dad8952795845eac`).
The host tree starts from `recovery-daily-iphone313-cow1/fat-files`, adds the
exact staged transport4 profile, and publishes that candidate's six managed
files. Its managed hashes match both the actual stage receipt's preimage
and readback dictionaries. The new chain preserves the normal production
aliases and every existing profile byte.

M68 cow2 requires router SHA-256
`3d5a90f9d1740f8da4c054ec09820b6c09d070edbea957a8009d3b2490aa0ba0`;
its candidate report SHA-256 is
`7c2212b30e9e757041182c98496b2d4c4044c63cd95f7661dee4f960c479d91a`.
N45 cow2 requires the resulting M68 router SHA-256
`7b621cf2643bdca748bf7bdbb7c5ba85750b9d63f2d426728333d4cbefbd2db5`;
its candidate report SHA-256 is
`c712eb26a13ebdd1ef122c46ee7261dc3f606e01a6015d53f418bd7631d4b4b9`.
The new router bytes themselves equal the earlier M68/N45 routers because
their trial paths, normal aliases and file guards are unchanged. The new
reports retain the changed current-router/source-report guards.

Both preparation and independent host fixtures passed dry run, publication,
individual rollback and full-chain restoration, preserving all 402 files.
Complete file-size/hash snapshots are retained as
`candidate-daily-*-cow2-independent-host-hashes2.json`. Executed offline:

```sh
python3 work/emmc-boot-20261006-001/prepare_daily_legacy_chain2.py
python3 work/emmc-boot-20261006-001/check_daily_legacy_chain2.py
```

The independent receipt is `daily-legacy-chain2-check-report.json`, SHA-256
`05db3f3c4e5dbaf0bc92532888303a4369f2a3dad9036adcf3bb2326f335e971`.
All earlier candidates and profiles remain immutable. There were no hardware,
UART, shared-source or live-router changes. This chain is frozen against
transport4; another USB publication requires explicit root steering and a
fresh isolated candidate rather than changing this one.

## Frozen production eMMC directories

Root requested three new path-only production siblings of the preserved
`work/daily-profiles-20261007-001/*-daily3` profiles. They are prepared under
`work/emmc-boot-20261006-001` as:

| Entry | New directory | Manifest SHA-256 |
| --- | --- | --- |
| 3.1.3 | `iphone313-emmc-daily-production1` | `e289c8d9e2b5213fc291750f5490ec0585ea6d1ad8ef38fa592336beb9c0d07a` |
| iPhone 1.1.4 | `m68ap-emmc-daily-production1` | `041088c83a81ea849c506f824ad477081f7d1d7be0646b147c3d1030eb584f27` |
| iPod 1.1.4 | `n45ap-emmc-daily-production1` | `60cd63e033ff8f02fdc3f37a5f7f07f4aa7ee84558902dd3798f9e6b53e1fc31` |

Only profile identity, every loader's exact `/profiles/<new-directory>/`
path, guarded command/script bytes, and their size/hash metadata changed.
Every payload is byte-identical to its daily3 input. Both the preparation
and a separately written checker verify all complete loaded file hashes,
CRC/size load triplets, final RAM hashes and cleared driver-arena hashes.
The four 7E18 postload policy words remain identical; legacy postload
policy is unchanged. Boot/runtime watchdogs and Camera replay remain off;
the final drained restart fallback and writable private-data policy remain.

The separate `candidate-daily-production1` router requires the actual
`stage-daily-n45-cow1/report.json` readback preimage
`9eeaac80ae193b0b26c6c179cf3c8d3bbfaab4b88d0b606b94f3df6bc4aaf938`.
Its report SHA-256 is
`80fae2594a4edf5841269f3f3648ee0df794f124ec1bad36c11ccaa19268df7a`;
its router SHA-256 is
`e186674287d156e327e220a70e4739402a1156046cf41783022ffa5323928ca2`.
Normal menu paths point to the three new directories. Existing normal
directories remain present and unchanged. Selector and Jumpdrive bytes are
reused exactly. RTC T retains the staged `n45ap-emmc-daily-cow2` finite
120-second COW trial and F remains Jumpdrive; no production profile was
booted unattended.

Both complete host fixtures start from
`recovery-daily-m68-cow1/fat-files`, add the exact staged N45 COW2 files,
and reconstruct the six current managed files from `candidate-daily-n45-cow3`.
Their managed hashes match the actual stage receipt before/after dictionaries.
Dry runs make no writes. Publication writes the router last; explicit rollback
restores all 449 files exactly. Full before/published/restored snapshots agree
byte for byte between the two fixtures. The private production validator
rejects stale loader-path metadata; the shared stager separately rejects a
stale RTC trial manifest. Its normal-profile admission guards scripts, so
root must also preserve/verify the frozen complete production inventory.

Executed offline:

```sh
python3 work/emmc-boot-20261006-001/prepare_daily_production1.py
python3 work/emmc-boot-20261006-001/check_daily_production1.py
```

The independent receipt `daily-production1-check-report.json` has SHA-256
`f53c3e95d6872e9c7f8c63587f38499acb3e6b383b234dd14ae6079265dee244`.
The full per-file inventory `daily-production1-freeze.json` has SHA-256
`82d1f6ee386bb85274de0d258d86ad908ba9d2d7a71bae1776b5890823e7daaa`.
These profiles and the standalone production router candidate are frozen.
Root will prepare a separate USB transport8 router using these exact normal
paths and the USB8 finite RTC trial, then stage the three production
directories plus trial and router last in one protected AHVBOOT window.
That router is a separate candidate; the frozen production-only bundle is
not revised. Root owns all staging, integrity/recovery checks and manual
acceptance records. This helper accessed no phone/UART/automount and edited
no shared source or live storage.
