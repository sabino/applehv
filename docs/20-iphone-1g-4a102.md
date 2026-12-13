# 20. iPhone 1G / M68AP build 4A102 inventory

These AHV-004 results were recorded on 23 September 2026. They cover archive preparation and M68AP bootloader execution, **not an iPhone OS boot**. Apple firmware and extracted files are retained only under ignored `work/` on the local host.

## Verified inputs

| Product | Apple archive | Size (bytes) | SHA-256 |
| --- | --- | ---: | --- |
| iPhone1,1 / M68AP | [iPhone 1.1.4 / 4A102 IPSW](https://secure-appldnld.apple.com/iPhone/061-4313.20080226.Sw39i/iPhone1,1_1.1.4_4A102_Restore.ipsw) | 169,946,442 | `25fa72bc07e1879646a690e49090ff376904128cfa333b606a19337d4d02b586` |
| iPod1,1 / N45AP comparison | [iPod 1.1.4 / 4A102 IPSW](https://secure-appldnld.apple.com/iPod/SBML/osx/bundles/061-4312.20080226.Btu45/iPod1,1_1.1.4_4A102_Restore.ipsw) | 173,519,589 | `9c3808664b6aee7ca90b53fab575db0f7a57a82ec842dfd8a78c6ca3e296aa94` |

These hashes matched the archive index used to locate the Apple-hosted files. Each `Restore.plist` independently reports product, version `1.1.4` and build `4A102`. `inspect-ipsw` accepted each ZIP and recorded member names, sizes and CRCs in private `work/{iphone1,1,ipod1,1}-1.1.4-4A102/inventory.json`. A separate streamed SHA-256 inventory of every regular member is retained as `member-hashes.json` beside each inventory. Archive identity does not prove signature validity or boot compatibility.

## Same-build comparison

Member names were compared after replacing board names `m68ap` and `n45ap` with one placeholder. The following conclusions use full member SHA-256 values, not just ZIP CRCs:

| Component | Observed comparison |
| --- | --- |
| `kernelcache.release.s5l8900xrb` | Byte identical, 3,356,266 bytes, SHA-256 `b468dee8f4a1441932bb7c027f30912198d68c1c17d87a3bbc2b33329ce82d4c` |
| `022-3896-4.dmg`, `022-3900-4.dmg` | Byte identical across archives; their roles have not been established here |
| Normal-boot `iBoot`, `LLB`, `DeviceTree` | Different board-named members and different hashes |
| DFU `iBEC`, `iBSS` | Different board-named members and different hashes |
| Primary root DMG | iPhone `022-3894-4.dmg`: 128,495,616 bytes; iPod `022-3893-4.dmg`: 132,075,520 bytes; different hashes and both begin with an `encrcdsa` encrypted-DMG header |
| Common display/recovery IMG2 resources and WTF DFU | Byte identical in the compared archives |

The iPhone iBoot member is 145,546 bytes with SHA-256 `b30c2977499e7f4ef3562fc7f213ecd2ed0227ff0a443a049ce7ccb7d4060153`. Its DeviceTree member is 43,146 bytes with SHA-256 `6d24acbb417be7afd187fe1530952d4a921baddf995fbcaba14a5a3f22befe8e`. The matching iPod members have different hashes. The shared kernelcache does **not** establish that the iPod machine can boot the iPhone root filesystem or satisfy its board drivers.

## Boot-input boundary

The archive's iPhone iBoot, LLB, DeviceTree and kernelcache are S5L8900 `1.0` containers with format byte `3`. [The S5L file-format reference](https://theapplewiki.com/wiki/S5L_File_Formats) describes format `3` as encrypted and the `0x800`-byte header plus footer layout. The new read-only `inspect-8900` command checks those layout bounds without extracting or decrypting data. It reports that the iPhone iBoot has a 140,288-byte encrypted payload starting at offset `0x800`, then a 128-byte signature and a 3,082-byte certificate. The DFU `iBEC` and `iBSS` members use format `4` (plaintext container payload), but they are restore-stage binaries; their existence does not make them a prepared normal-boot iBoot or an M68AP run.

The pinned QEMU fork exposes only the `iPod-Touch` machine. Its source reads a **raw** iBoot file into guest RAM at `IBOOT_BASE` and sets the reset PC there. It also requires a 1 MiB NOR image and a page-directory NAND representation. Its N45AP reference inputs were prepared outside the IPSW. Thus an IPSW or encrypted IMG2 member cannot be supplied as `iboot` and honestly counted as a boot attempt. The encrypted root DMG is likewise not a ready NAND directory. Nor would relabeling the existing N45AP machine create iPhone hardware.

## First restore-stage smoke test

The plaintext payload of the **iPhone** `iBEC.m68ap.RELEASE.dfu` was extracted into ignored private work storage after its 8900 bounds were checked. This 98,304-byte restore-stage binary has SHA-256 `c387e00aac60acdb0fd37c401ba1b1a7e21d08d52a5c7c2edbad04cd1ca56d8a`. A 20-second, headless TCG run used the existing `iPod-Touch` model, this iBEC as its direct entry, a private copy of the prepared N45AP BootROM (`220027d6f8ea24603f8c5ad5e920ab553d85a9cd809d79c7e6f6f0eefdc2bc95`), a private copy of the prepared N45AP NOR (`9f86a537c19c0193e72e52e60d127f4991eca813b037ff833a1ed1ab9c7dad00`), and an empty private NAND directory. QEMU binary SHA-256 was `4865aa328265da7c403151eb52e8a447e0ad3cefc252ce5a8854e0bbec0e50d9`. The exact command, private inputs and 91-line serial log are under ignored `work/iphone-ibec-on-ipod-smoke-001/`.

The serial output identified `iBEC` build `iBoot-204.3.14`, initialized display/USB paths, then printed `Entering recovery mode, starting command prompt` and a `]` prompt. Earlier lines repeatedly reported `Ignoring image with mismatching security epoch`; the supplied NOR was the N45AP baseline, so this result must not be interpreted as M68AP NOR compatibility. The process remained alive until the 20-second timeout; stderr and QEMU unimplemented-device logs were empty. No kernel, root filesystem, SpringBoard or usable iPhone interface ran. This test shows only that some M68AP restore-stage code executes against the current shared SoC model, and it exposes a concrete input mismatch before a normal boot can be attempted.

A second private run under `work/iphone-ibec-on-ipod-smoke-002/` reached the same prompt. Sending `help` listed a phone-specific `radio` command; sending `radio detect` printed `Radio board detected.` This is a **false positive in the mixed-board experiment**: the existing QEMU model has no emulated iPhone radio board. The following static analysis establishes why the current register response produces that result.

## Ghidra trace of radio detection

The Ghidra MCP imported an analysis-only ELF wrapper around the unchanged raw iBEC payload at the QEMU load address `0x18000000`. The wrapper and its provenance are private under `work/ghidra-iphone-4a102/`; the payload retains SHA-256 `c387e00aac60acdb0fd37c401ba1b1a7e21d08d52a5c7c2edbad04cd1ca56d8a`. The ARM little-endian wrapper supplies format and load-address metadata only. It is not used as a boot input. Ghidra selected its general `ARM:LE:32:v8` language, which does not establish the physical CPU architecture of this firmware.

String cross-references and the command table identify the Thumb radio command handler at `0x18000d20`. Its detect branch at `0x18000da8` loads pin encoding `0x701`, calls the helper at `0x18002600`, and calls the read helper at `0x180024b0`. The first helper writes `0x00070100` to `0x3e400320`. The read helper selects GPIO bank 7, bit 1: it reads a word at `0x3e400004 + 7 * 0x20 = 0x3e4000e4` and tests mask `0x2`. A zero result takes the branch to the radio-present message at `0x18000ed4`; a nonzero result prints that no radio board was detected.

The pinned QEMU `hw/arm/ipod_touch_gpio.c` handles only offset `0x2c4` in its read callback and returns zero for every other GPIO offset. Its write callback ignores all writes. Thus the read at offset `0xe4` supplies the low bit value that this iBEC interprets as an installed radio board. This explains the existing console observation without implying a working baseband. The firmware's detection predicate is established; full GPIO configuration semantics, electrical behavior and a working radio transport remain unmodeled. A future M68AP profile must specify this input explicitly and test both present and absent states.

MCP verification covered import, asynchronous analysis/indexing, string and literal code search, cross-references, disassembly, decompilation, function rename, comment readback and a successful save request. The read helper is annotated as `gpio_read_pin` in the local analysis project. Raw binary import was rejected because the exposed import tool has no processor or load-address options, so the wrapper was necessary. The metadata tool continued to report its initial zero-instruction/one-function counts and `Analyzed: false` after the project-status tool reported completed analysis and code search reported 499 functions. This status inconsistency did not prevent analysis. Restart/reopen persistence was not tested.

## Local decryption and filesystem inspection

The user's follow-up authorized local investigation using [The Apple Wiki key pages](https://theapplewiki.com/wiki/The_Apple_Wiki:Key_pages) and [blacktop/ipsw](https://blacktop.github.io/ipsw/). Public keys were obtained for this specific local preparation and kept outside git. The 4A102 iPhone root-image record was retrieved through the wiki's documented semantic JSON interface. Original archives remain unchanged. No activation procedure or new signature-check bypass was added.

The official Linux `ipsw` release `3.1.723` was installed under ignored `vendor/tools/`, with archive SHA-256 `9ed2a84e47e96bf1ae554a955da9df53363093a9580eb281783ae46bef269b12` checked against the GitHub asset digest. OpenSSL decrypted the bounded 8900 format-3 payloads using the public legacy container key. Every extracted IMG2 header passed its CRC32 check, and its declared payload and padding were bounded by the decrypted container. These checks establish consistent decoding, not signature authenticity.

| Prepared local artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| M68AP normal iBoot, raw | 139,264 | `17bb2b762e32b7230334fd453bd9ffe408b514f497b3df26911f5023ca6d5f22` |
| M68AP DeviceTree, raw | 35,816 | `ab3726ebc273c2a3e83290a6cff7082efb050e2c6ae6d5e064ac496629f0073e` |
| Root DMG, decrypted | 128,371,697 | `0d94bcc2f75611cf77effa44d8fba43c09a97de875741dde69005d46895aae99` |
| Root HFSX partition | 279,535,616 | `14fbd2206049e6d48a17791a92c1ddda0ff82a71638f0b9bfdb4107dcc576b90` |
| Decompressed ARMv6 Mach-O kernel | 6,014,240 | `82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f` |

`ipsw dtree` parsed the raw M68AP tree. `ipsw disk dmg` decrypted the root disk and extracted partition 3. The decryption invocation returned exit 1 after writing a valid output because it fell through to the partition-selection check; a separate read accepted the resulting UDIF image and listed its partitions. The `ipsw disk hfs` reader rejected HFSX, and `ipsw kernel dec` rejected the legacy `complzss` input because that command expects an IMG4 wrapper. These are recorded tool limitations, not evidence of corrupt firmware.

The official standalone Linux 7-Zip `26.03`, also installed only under ignored `vendor/tools/`, read the unmodified HFSX image successfully. Its download SHA-256 is `dc99eff5008f1ab79bd7084c68513701547a808a89502bf4133683535ab3c695`. The filesystem lists `MobilePhone.app`, `Preferences.app`, SpringBoard and CoreTelephony's CommCenter. Extracted `SystemVersion.plist` independently confirms version `1.1.4`, build `4A102`. The filesystem's kernel container has a different outer hash, but its decrypted compressed payload is byte identical to the IPSW's kernel payload. A local bounded LZSS decode produced the Mach-O listed above and matched the embedded Adler-32 checksum. The existing `inspect-macho` command accepted it. No root-filesystem bytes were edited.

Private evidence is under `work/iphone-4a102-preparation-001/`: component metadata, tool provenance/logs, filesystem inventory, selected-file extraction, kernel comparison and decompression records. This supplies usable analysis inputs; the HFSX image still needs an appropriate NAND/FTL representation for this QEMU model.

The decoded M68AP tree also gives a concrete board-model agenda: `/arm-io/i2c0/pmu` declares `pmu,pcf50635`, whereas the current QEMU machine instantiates `pcf50633` on its second I2C controller. The phone tree places `baseband,m68` under UART1, `bluetooth,m68` under UART3 and the Merlot panel under SPI1. These declarations establish guest expectations; they do not prove register compatibility between PMU variants or justify moving a device without tracing its bus accesses.

## Normal iBoot: observed epoch mismatch and model change

The first normal-iBoot run used the raw M68AP iBoot above with private N45AP ROM/NOR copies and empty NAND. It produced no serial output during a 20-second run. A subsequent instruction trace and QMP register snapshot in `work/iphone-iboot-on-ipod-smoke-003/` located the CPU at the deliberate halt loop `0x18001e3c`. The intermediate `smoke-002` diagnostic failed to start because its Unix socket pathname was too long; the succeeding diagnostic used a short temporary socket path.

Ghidra analyzed an ELF wrapper preserving the raw iBoot at `0x18000000`; wrapper SHA-256 is `b8510f2ef7cd79c68886bce50df1fb709a53e3650c008ef53420f20bdd045e27`. Function `0x180028b0`, now annotated `miu_init_check_epoch`, reads `0x39a00044`, shifts right by 24, and requires value **3**. Failure calls the panic routine at `0x18005420` with the epoch-mismatch diagnostic, then writes `0x00100000` to the watchdog address `0x3e300000` and spins. The upstream SYSIC model identifies offset `0x44` as `POWER_ID` and hard-codes **2** in that upper byte. The trace shows the failing branch before console output becomes available.

Local QEMU commit `001ca3d` on `applehv/linux-build` adds a startup-only machine property `sysic-epoch`. The default remains **2**; selecting **3** supplies the observed M68AP iBoot requirement. It does not patch guest instructions or infer the rest of the controller's hardware behavior. Values are bounded to one byte, guest writes to this modeled ID remain ignored, and changing the property after machine initialization is rejected. No complete M68AP machine profile has been added.

The rebuilt binary has SHA-256 `eadaea4b81d0fe2c3095f4ec50c7df1d06734d34cf456e1ff872cce777efc0c5`. A ten-second run with `-M iPod-Touch,...,sysic-epoch=3` in `work/iphone-iboot-on-ipod-smoke-004/` progressed to serial output, SPI/power initialization, SysCfg scanning and the M68/NSC-Merlot display initialization path. It still rejected the N45AP NOR images for epoch mismatch. The supplied NAND was empty; no kernel or userspace ran. The last sampled PC was in the timer-read routine at `0x180034c0`, and the trace included UART polling/scheduler activity. A sampled PC alone does not establish the next hang's cause. The reported 6000 mV battery value comes from the existing model and is not a real iPhone measurement. No guest-rendered image or controlled input was validated in this run.

The optional original-fixture check [check_qemu_sysic.py](../scripts/check_qemu_sysic.py) passed for the default, epoch 3 and byte endpoints 0/255. It checked physical register reads, ignored writes, completed system-reset events, rejected runtime changes, rejected startup values -1/256, and verified that the synthetic test CPU remained paused. The complete iPod UI workload was not rerun for this change. Ghidra also imported the decompressed Mach-O kernel directly; subsequent kernel analysis is separate from this iBoot result.

## Portability and PinePhone packaging

Decryption and reverse engineering expose existing executable code and its hardware assumptions. They do not recover a complete, recompilable Apple source tree. Shared ARM ancestry alone does not supply the required privileged CPU, MMU, interrupt, storage or peripheral behavior. The user subsequently selected a native XNU port as the PinePhone target; [ADR-009](adr/009.md) and [Chapter 21](21-pinephone-native-port.md) supersede the prior runtime-packaging proposal. QEMU remains the comparison environment. No universal native ARM image or PinePhone boot is established here.

## Updated Ghidra MCP verification

The user's local `0.2.5+firmware.1` changes were exercised on 23 September. Explicit raw import now works: `ARM:LE:32:v6`, base and ARM entry `0x18000000`, on the unchanged M68AP iBoot. Live metadata reports analyzed status, 38,708 instructions and 669 functions with the expected payload hash. Decompilation independently reproduces the epoch check without an ELF wrapper. The old wrapper's function annotation survived the user's server restart; new raw-program annotations were added and the save call completed. Restart persistence of the new annotations was not separately tested.

Kernel symbol lookup and platform-function decompilation also succeeded; [Chapter 21](21-pinephone-native-port.md#first-static-kernel-evidence) records the findings. Code and string indexes still reported not ready after refresh, and literal code search returned an indexing-not-complete error. Raw import/live metadata are validated improvements; search rebuilding is not yet validated. Private tool evidence is in `work/pinephone-planning-001/ghidra-validation-002.json`.

## Next AHV-004 experiment

1. Specify a separate M68AP machine profile with an explicit initial boot stage and board identity. Reuse only S5L8900 devices whose behavior is supported by traces; enumerate the phone-specific GPIO, PMU, radio/baseband and storage accesses as they appear.
2. Prepare consistent M68AP NOR and NAND/FTL inputs from the now-available 4A102 components and unmodified HFSX root. Review storage integrity and boot-service expectations before using upstream generators. Preserve the current baseline and keep each transformation and run isolated.
3. Run the M68AP profile under local QEMU, capture the first observable divergence, and add small original synthetic device tests before changing responses. Keep the validated 3A101a N45AP command as a regression.
4. Promote the compatibility row only after an independent repeatable iPhone boot, guest-rendered frame and controlled input. Persistence, keyboard response and PinePhone execution remain separate gates.

At this checkpoint, normal M68AP iBoot and analysis inputs are prepared and one controller mismatch is resolved experimentally. A complete M68AP QEMU profile, consistent M68AP storage, iPhone kernel execution and iPhone userspace execution remain outstanding. The [upstream QEMU-iOS README](https://github.com/devos50/qemu-ios) currently lists iPod touch 1G/2G support; its [iPhone 2G request](https://github.com/devos50/qemu-ios/issues/262) contains no implementation branch or result.
