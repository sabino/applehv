# AppleHV

**iPhone OS on the original PinePhone · research source release**

Adapted XNU runs original iPhone OS on the A64. On the 3.1.3 profile, the
owner unlocked the phone, took a photograph, powered it off and opened the
same photograph after cold boot. [Physical record](validation/pinephone-owner313-daily-2026-10-07.json)
· [Research Atlas](https://sabino.pro/ios/) · [Preparation guide](docs/PINEPHONE-SETUP.md)

**Fresh installation is incomplete.** The source can prepare private firmware
inputs. The offline eMMC assembler requires locally reproduced boot payloads.
A clean checkout cannot yet generate every payload. Do not flash its output.
The [open steps](specs/public-reproduction-chain.json) identify the remaining work.

```sh
python3 scripts/prepare_public.py profiles
python3 scripts/prepare_pinephone.py plan
```

This source snapshot omits private history and operator instructions. Some
historical reports have redacted paths and identifiers, so their digests can
differ from the original evidence. The legacy hardware tools have placeholder
device paths. The generated eMMC candidate has not been installed on a new
phone. See [distribution boundaries](docs/17-security-and-distribution.md).

## Research history

The requested target is now a **native XNU port on the original PinePhone**, booting directly into the original iPhone OS userspace. This direction was clarified on 23 September 2026. A partial native adaptation now reaches an interactive 4A102 UI on the physical PinePhone, with native touch and battery reporting; a complete usable phone system remains unvalidated. Local QEMU-iOS remains the firmware debugging and comparison environment. The earlier bare-metal hypervisor design remains optional research. See [the native-port decision](docs/adr/009.md) and [the feasibility and SD-image plan](docs/21-pinephone-native-port.md).

The name is provisional and the project is independent of Apple and PINE64. Nothing here establishes redistribution rights to Apple software.

## Current status

[Consolidated project summary and priorities](docs/51-project-status.md).
[Public reproduction status and setup entry point](docs/PUBLIC-REPRODUCTION.md).

Original iPhone OS 3.1.3 / 7E18 is fully extracted and compared with 1.1.4.
Its adapted kernel now reaches original launchd, successful full root/data
filesystem checks and a read-only root with RAM-backed writable data on the
physical PinePhone. Subsequent Jumpdrive recovery and all 14 protected-region
hashes pass. This accepts Stage 3's physical port and storage isolation.
[Physical userspace evidence and limits](docs/107-iphone313-physical-userspace.md).
Stage 4 now reaches the English lock screen and home screen in QEMU through
the shared display service, stock software renderer and original input
consumers. The physical profile initializes the real GT917S, publishes the
original Z2 and Home-button paths, submits stock frames through the PinePhone
panel pipeline and completes a bounded synthetic Home/slider replay. Human
finger input and a panel photograph were not captured during the unattended
run. [Stage 4 and selector acceptance](docs/109-iphone313-stage4-and-selector.md).
The earlier headless run established SpringBoard main/UIKit before its
missing-display assertion. [Headless QEMU evidence](docs/106-iphone313-headless-userspace.md).
Storage, software AES, partition policy and A53 compatibility use shared
code with exact-kernel bindings; the existing 1.1.4 regression still passes.
The original framebuffer selector now runs before profile loading on the
physical PinePhone. Its twelve-second unattended default selected 3.1.3,
passed a validated one-shot record through an A64 RTC retention register,
loaded the guarded 7E18 profile and returned to Jumpdrive by watchdog.
[Selector design and earlier inspection](docs/103-iphone-3.1.3-and-boot-selector.md).

The 7E18 camera port shares the OV5640/CSI/DMA/still stack with exact-build
H1ISP/IOSurface bindings and an original kernel JPEG encoder behind the stock
AppleJPEGDriver client. The clean candidate supports stock YUYV geometry and
changes zero Apple userland text words. Host decoding tests pass and QEMU
publishes both providers. The owner now accepts the corrected clean profile
on the PinePhone: preview, shutter, thumbnail and photo opening in Photos work.
The owner reopened the photo after reboot. Private-data readback contains three
decodable 1600×1200 JPEGs and three 320×480 PNG screenshots. Forced reset left
the data clean bit clear; a verified fsck repair changed one private-data header
sector and preserved every image hash. Root/M68/N45/GPT remain unchanged.
Operation is slow; camera speed work is paused by the owner. The successful initial
Camera hand test occurred after the previous UART capture expired; the reboot
capture records a camera power-restore failure before halt completed.
[Camera checkpoint](docs/110-iphone313-camera-port.md).

The owner now accepts clean 7E18 Power-slider poweroff. Continuous UART records
successful Camera restoration and final storage drain before the AXP803 request.
Complete read-only recovery retains clean root/data without repair, all six
earlier photos/screenshots, a new fourth JPEG, and protected M68/N45/GPT bytes.
Automount is resumed. USB/usbmux is now the main track, followed by USB networking;
sensors proceed in parallel. The owner's selector blinking report is tracked
separately. [Native halt acceptance](docs/111-iphone313-native-halt.md).

The listener-gated 7E18 USB trial now passes real Linux enumeration, stock
usbmuxd listing, local Pair/Validate, ideviceinfo, syslog relay and AFC photo
retrieval on two physical boots. USB serial equals stock lockdownd's stable
synthetic UDID; the retrieved JPEG matches its accepted readback hash.
Both boots used the authorized host usbmuxd restart after an initial preflight
failure. Production USB and automatic discovery without that fallback remain
open. [Physical USB services](validation/pinephone-usb-local-services-2026-10-07.json).

Two paths must be kept separate:

- **iPod reference:** N45AP/S5L8900 emulation boots iPhone OS 1.1.4 to an interactive SpringBoard. Touch, keyboard and partial CPU rendering have received fixes. This is our comparison environment; app coverage and graphics remain incomplete.
- **PinePhone port:** a custom bootstrap and A64 adapters execute the original XNU 933 in AArch32. Physical N45AP 4A102 userspace now reaches interactive SpringBoard with touch, buttons, offline Photos pinch and Settings brightness. The headless partial QEMU model validates original framebuffer/power consumers and clean reboot, but its normal tree disables Z2 and a SPI2 variant can abort before touch.
- **Physical PinePhone:** the user verified unlock, app/Settings taps and Auto-Lock changes. A roughly 13-minute interactive run recorded 1,476 monotonic touch frames, including 470 active two-contact frames, and returned through a clean UART reboot. Auto-Lock “Never” persisted, data fsck passed and the root hash stayed unchanged. The read-only AXP803 adapter now publishes a genuine original `IOPMPowerSource`; original SpringBoard consumption was checked in QEMU and real battery data on the phone. USB sustained dimmed idle and brief wakes, but the initial bright lockscreen drew some battery power. Native temperature was unavailable. See [touch](docs/85-pinephone-touch-gate0.md) and [battery/power](docs/86-pinephone-native-battery-and-power.md).
- **QEMU feedback from hardware:** the PinePhone model uses the measured 24 MHz counter timing and a minimal A64 watchdog reset. A partition-level root read-only probe keeps root writes out of the storage provider while leaving `/private/var` writable. On a disposable data copy repaired offline, a guest file survived `sync(2)`, guest watchdog reboot and fresh-process readback; full data fsck exited 0 before boot and after both runs, and the root hashes stayed unchanged. The second process did not reach `BOOT_TIME` in its 50-second window, so the QEMU boot race remains open. Physical root writes remain disabled. See [the emulator results](docs/81-pinephone-qemu-physical-feedback.md) and [the current diagnostic](docs/82-pinephone-power-and-hfs-integrity.md).
- **Immediate milestone (AHV-026):** integrate a separate iPhone1,1 M68AP 4A102 profile while preserving the accepted N45 native entry. The stock activation/emergency screen runs in QEMU and on the phone, where the user confirmed slider and information-panel touch. An isolated QEMU candidate now reaches the stock lock screen without the waiting-for-activation alert; clean reboot, data fsck, unchanged root and preservation of N45 pass. The physical candidate now reaches the home screen without the waiting alert; the user confirmed Settings and Photos by touch. Clean reboot, full data fsck and unchanged M68/N45 roots pass. Stock M68 screenshots now save and automatically extract to pixel-identical PNGs; Camera app capture remains open. [Screenshot preference and phone evidence](docs/97-m68ap-screenshot-preference.md). Native buffer capture is accepted separately below. EG25-G/CommCenter and cellular-network integration follows this gate as separate hardware work. See [the separate profile](docs/91-pinephone-m68ap-profile.md), [activation research](docs/92-iphone-offline-preservation-research.md), and [the bounded test handoff](docs/93-m68-activation-test-handoff.md).
- **Rear-camera Gate 0 (AHV-027):** the native poller reads the PinePhone OV5640 as `0x5640` over PE12/PE13 at reset address `0x3c`, with error 0 and restored power/clock state. Clean reboot, data fsck and unchanged roots pass; pre-trial M68 data and the accepted home-screen boot profile are restored. Camera app preview/capture and the frame bridge are not implemented. [Probe and sources](docs/94-pinephone-camera-gate0.md), [M68 interface map](docs/95-m68ap-camera-interface-map.md).
- **Rear-camera buffer capture (AHV-028):** one real 640×480 UYVY frame lands in reserved DRAM through A64 CSI. UART reports CRC32 `12e2553c`, nonconstant luma 2..6 (mean 3.982), intact guards and restored sensor/CSI/power state. The first frame is very dark; image quality remains unmeasured. Clean reboot and all eight interval storage hashes pass with every guest volume read-only and no data restoration. The HOME profile is restored; the phone remains in recovery. Host checks pass 38 CTests, 463 Python tests and audit; QEMU gates boot/reboot only. Display, BGRA conversion and the Camera app bridge remain separate work. [Register sources and evidence](docs/96-pinephone-camera-capture.md).
- **Rear-camera preview (AHV-030):** the owner accepts upright, room-light stock Camera preview on one core after the cacheable-ring fix. Native completion is 29.507 fps and panel updates 30.263 fps; distinct renderer-selected images remain 7.904 fps. Sensor/CSI/power restoration, clean reboot and all eight preview-interval storage hashes pass. The CPU1 trial remains deferred. [Exposure evidence](docs/98-pinephone-camera-exposure-preview.md), [execution decision](docs/99-pinephone-camera-offload-feasibility.md), [app bridge and measured rates](docs/100-pinephone-camera-app-bridge.md).
- **Durable photo saving (AHV-031):** two genuine 640×480 stock JPEGs and thumbnails save through Camera and PhotoLibrary, preview resumes, and the owner confirms both reopen after a fresh boot. Both JPEG hashes remain identical across reboot. Both full 512 MiB data readbacks are clean, pass fsck 0 and preserve all nine protected regions. The first photo's initial black view resolves after reboot; its stored JPEG decodes normally. 45 CTests, 466 Python tests, sanitizers, exact QEMU boot/reboot and audit pass. [Saving contract and acceptance](docs/101-pinephone-camera-still-saving.md).
- **Camera display rate (AHV-032):** the matched phone comparison raises distinct image selection from 7.893/s with two entries to 16.520/s with six while preserving retirement checks and one producer surface. Full-queue drops fall from about 73% to zero. A later owner-accepted trial selects 17.785/s and keeps Camera charging at a median +101 mA with the reviewed 900 mA USB input limit. All seven JPEGs, clean reboot, full data fsck/readback and protected hashes pass. Downstream loss, interactive slowdowns and better saved-photo quality remain in progress and are deferred to the next session at the owner's request. [Measured improvement and limits](docs/102-pinephone-camera-render-rate.md), [charging trial](docs/86-pinephone-native-battery-and-power.md).
- **Retained N45 baseline:** the user confirmed pinch zoom in a synced offline Photos fixture, a visible minimum on the Settings brightness slider, Power blank/wake and Volume Down screenshots. The latest full data copy passed hash, clean-bit and fsck checks with the root unchanged. Matched speed benchmarks, the QEMU boot race, connectivity, audio playback, GPU acceleration and full iPhone-profile support remain open. See [the latest validation](docs/19-validation-report.md), [brightness](docs/88-pinephone-settings-brightness.md) and [screenshots](docs/89-pinephone-screenshots.md). Volume Down captures are saved and automatically extracted on recovery; N45 Photos hides Camera Roll, so they do not appear in its gallery. The native spinlock helper passes host tests, an original EL0 CPU probe and original-process QEMU integration, and now runs on the phone. The current launch callbacks install before the UI without a periodic PID scan; the phone session records 35 installations and working interactions. The user reports a faster feel after waiting and slower behavior immediately after boot. Repeatable physical OFF/ON UI timing shows much lower SWP trap rates with little consistent change in mean frame gaps; the startup regression remains open. Earlier idle median SWP traps fell from 964/s to 1/s. No app-latency or frame-rate speedup is quantified; see [spinlocks](docs/90-pinephone-spinlock-speed.md).
- **Earlier native QEMU display checkpoint:** the native framebuffer service publishes a global CoreSurface, handles initial submissions and software frame notifications, and has a one-shot console-routing handoff for nondefault surfaces. A bounded GDB/QEMU capture verifies mapped descriptor copies: scanout shows the original setup graphic for sequences 3–8, with default-surface bytes matching scanout from sequence 5 onward. A later capture pins the first black frame to sequence 18: the guest explicitly selects no surface and requests opaque black, while default backing retains the setup image and sampled power fields stay enabled. A separate controlled run captures `SBAwayController dimTimerFired` calling the original LayerKit blank routine before its first black frame. This is the guest's intentional dim path. The QEMU window and verbose terminal are closed. That earlier capture did not establish interaction; subsequent physical trials now confirm native touch, Home, Power and pinch. An original IOAudio2 publisher clears the measured empty-device media startup fault; playback remains unsupported. See [graphics memory](docs/62-native-graphics-memory.md), [audio](docs/61-native-audio-provider.md), [HID startup](docs/57-native-hid-startup-and-sensor.md) and [display service](docs/59-native-display-service.md). Dependable applications, complete physical board support, Wi-Fi, audio output, modem and a validated native installation remain open gates.

The exact-capacity [eMMC image](docs/75-pinephone-emmc-preparation.md) has been written to the PinePhone's 31,268,536,320-byte user area after the user chose to skip backup. It contains the iPod touch 1G 1.1.4 HFSX root, a writable HFSX data volume and FAT boot files. All 232 write chunks passed readback; a separate USB check matched the GPT, first MiB and all three partition hashes. The SD recovery selector preserves Jumpdrive. Physical XNU mounts `disk0s1` read-only and `/private/var` writable and now reaches a bounded interactive UI; a complete usable phone remains unverified. The current HFS root/data volumes now have verified recovery copies for the writable-storage experiments. There is no verified restore archive of the old postmarketOS installation.

See [writable storage](docs/49-pinephone-writable-storage.md), [source options](docs/50-xnu-source-options.md) and [the validation history](docs/19-validation-report.md). No matching public XNU 933 ARM source was found; related desktop XNU and later community ARM trees are references, not verified replacements.

The [external console capture](docs/53-native-console-capture.md) records boot text without screenshot transcription. [Mali acceleration options](docs/54-mali-acceleration-options.md) describe a later rendering backend; no native GPU acceleration is implemented.

## Implementation and validation history

Rows below record individual milestones and their limits at the time of the test; later rows and the current status above supersede earlier stopping points.

| Component | Actual status |
| --- | --- |
| Portable C17 bus, event clock, synthetic IRQ/UART/timer | Builds and passes local tests |
| Deterministic synthetic device demonstration | Runs; executes no guest CPU or Apple firmware |
| Python ZIP/IPSW, S5L8900 header and raw 32-bit Mach-O inspection | Tested on original synthetic fixtures; iPhone 4A102 archive inventoried locally |
| Local asset manifests and input hashes | Tested; integrity is not authenticity |
| Isolated QEMU work-directory preparation | Tested with a fake executable; never silently launches it |
| Linux KVM capability reporter | Runs; current validation host has no `/dev/kvm` |
| AArch64 QEMU-virt EL2 capability probe | Builds and runs under local QEMU TCG; no physical hardware execution |
| Original AArch32 CPU diagnostic | Boots on QEMU's A53 model; hello world through a Device-mapped UART, seven CPU checks and an unexpected-fault control pass; legacy PPMR access raises Undefined |
| Shared ARM64 boot probe | An Image-shaped U-Boot handoff candidate runs on QEMU `virt`/A53; the user confirmed its blue LED entry marker on a physical PinePhone. Physical UART, screen output and Apple code remain untested |
| Partial PinePhone QEMU contract | A local AArch64 QEMU fork runs original probes with the PinePhone DTB and models UART0 output, green/blue LED state, GICv2 distributor/CPU windows and first MMC0 and read-only RTC contracts. Thirteen synthetic checks, the shared boot probe and both AArch64 EL1 and AArch32 SVC timer IRQ probes pass; the 32-bit probe also reaches UART/GIC through a stage-1 Device mapping. This is not a complete A64 machine or iPhone OS boot |
| PinePhone QEMU microSD slice | The partial machine exposes an Allwinner SD host model at the A64 MMC0 address. A synthetic card CMD0, interrupt status and SPI 60 path pass QTest; the original ARM64 boot probe still passes. This earlier MMC0 check did not exercise MMC2; the distinct eMMC check appears below |
| PinePhone QEMU eMMC slice | MMC2 at `0x01c11000` has a distinct synthetic eMMC card backed by SD drive index 1; MMC0 remains microSD. Original XNU selects `disk0s1`, mounts `/` read-only, mounts `disk0s2` at `/private/var`, and reaches launchd `BOOT_TIME` through an explicitly enabled writable MMC2 provider. A fresh QEMU process reads back changed root and data sectors. Root writable remount and complete physical A64 power/timing behavior remain unverified; later physical boot evidence is recorded separately in chapter 80. See [MMC2 contract](docs/76-pinephone-mmc2-emmc.md) |
| AArch32 MMC0 sector probe | An original guest CPU probe runs with its MMU on, initializes a synthetic microSD card, takes interrupt ID 92 and verifies all 512 bytes read through the controller FIFO. A one-byte corruption is detected. No Apple code or physical phone executes in this test |
| Synthetic GPT transport probe | A returning AArch32 IRQ path reads three sectors from a disposable QEMU card and checks a data pattern, primary GPT header CRC and first partition entry. Three separate corruptions are rejected. A later private native run also discovers this card through XNU; this original probe itself executes no Apple code |
| Synthetic MMC0 persistence | An original AArch32 probe writes one sector through CMD24 and reads it back in a separate QEMU process. Whole-card hashes confirm only that sector changed. This is transport validation outside XNU; OS settings persistence and eMMC remain untested |
| XNU storage adapter research | Apple's pinned IOStorageFamily 1.5.2 source and the private 4A102 binary establish the generic block-device match, legacy read call and a verified 24-slot vtable suffix with 19 pure virtual methods. An original named A64 MMC adapter registers in a private XNU diagnostic; the real storage and GPT drivers discover its synthetic partition |
| 4A102 kernel entry on PinePhone QEMU contract | A captured iPod iBoot handoff and live Apple tree can be relocated into the partial A64 machine. The unchanged common iPod/iPhone ARMv6 kernel executes its entry and `_arm_init`, then faults on its ARM1176 PPMR access. The archived M68AP tree reaches the same early frontier but has zero CPU clock placeholders; no OS boot or native port is established |
| A53 timebase diagnostic | An original AArch32 probe reads an increasing 64-bit physical counter and takes timer IRQ 30 in the partial PinePhone QEMU machine with its MMU on. This is CPU-side timer evidence, not XNU integration or a physical PinePhone measurement |
| Private XNU A53 timer diagnostic | An original A53 callback adapter reached the 4A102 kernel's FIQ/decrementer path in an isolated staged-memory run. A subsequent GIC SGI/IRQ diagnostic executed `_rtclock_intr` and reached IOKit startup. The Samsung power driver then stalls; userspace did not boot |
| Private XNU power/storage isolation | Hash-pinned diagnostic trees omit the Samsung power node, then the two same-name Samsung flash nodes. XNU passes their startup and reaches an MBX initialization line. Repeated Data Aborts persist without flash nodes, so their cause remains unproven. The later native MMC diagnostic enumerates a synthetic partition; root mount remains open |
| Private XNU MMC storage | The original read-only adapter initializes modeled MMC0, completes 39 real XNU sector reads with deferred callbacks, and lets the embedded GPT driver publish `disk0s1`. A damaged GPT is rejected with observed MBR fallback. The card has no HFS filesystem; userspace has not booted |
| Private XNU HFS root volume | The native MMC provider reads the original iPod 4A102 HFSX root; debugger observation confirms `vfs_mountroot` returns zero. Startup then waits in the Apple platform secure-root handshake before root-vnode installation or launchd. No physical PinePhone execution |
| Native IRQ registration | The A64 timer handler survives original XNU CPU registration; CPU startup and AES interrupt-source creation advance. AES then waits for the missing Samsung power/key-control provider. HFS mount still returns zero; no userspace boot |
| Native software AES and early userspace | Original software service completes the platform handshake; XNU installs the root vnode and reaches the init loader. Six AES known-answer and seven service cases pass. PID 1 runs dyld, then userland mount/launchctl/nvram tools report errors before a reboot. Full userspace startup, SpringBoard and physical hardware remain unvalidated. See [chapter 48](docs/48-pinephone-native-software-aes.md) |
| Private XNU native calendar | An original reader obtains UTC from the modeled A64 RTC. A private platform adaptation initializes XNU calendar time and reaches the `disk0s1` wait within a five-second test. Invalid calendar input panics; no root mount or userspace yet |
| Private XNU console diagnostic | A byte-preserving tree work copy and two private staged-memory substitutions let the real 4A102 kernel print early verbose text through modeled A64 UART0. It stops making console progress before userspace; this is not a native PinePhone boot |
| N45AP QEMU-iOS integration | Local Linux build and three private 3A101a runs reached iBoot, kernel, launchd and a responsive SpringBoard on 2026-09-23; display and Safari limitations remain |
| N45AP 1.1.4 / 4A102 comparison | Boots through XNU to SpringBoard. An isolated data-volume setup seed reaches the home screen; a correctly scaled touch dismisses its dialog. CPU MBX 2D/3D rendering is partial. One guest-produced USB device-descriptor request completes; normal host setup and durable data remain open |
| Native writable storage and early service startup | Two HFS volumes mount, queued sector writes reach the working image, and launchd emits `BOOT_TIME`. The second boot passes write correlation and reads 53 previously changed sectors; no native graphical session or physical OS boot. See [chapter 49](docs/49-pinephone-writable-storage.md) |
| Native display setup-frame capture | A bounded mapped-descriptor QEMU capture shows the original setup graphic on scanout for sequences 3–8; default backing matches from sequence 5. At sequence 18 the guest explicitly submits a null surface with an opaque-black background while default backing retains setup pixels. A separate run identifies SpringBoard's dim timer and LayerKit blank call as the source; the wake path remains open. No stable graphical boot, home screen, touch interaction or physical display is established. See [chapter 59](docs/59-native-display-service.md) |
| Full iPhone profile and usable native PinePhone image | **Not implemented or validated** |

## Start here

Prerequisites: a C17 compiler, CMake 3.16+, Make, and Python 3.10+. Running from the repository requires no Python package download. AArch64 probe builds additionally need Clang and LLD.

```sh
make test
./build/applehv-lab
./build/applehv-host-probe
python3 -m applehv doctor
python3 -m applehv machines
```

The lab's success marker is `SYNTHETIC_LAB_PASS`, not an Apple boot message.

Run the original CPU diagnostic with Clang, LLD, llvm-objcopy and QEMU supporting `virt-11.1`:

```sh
python3 scripts/run_cpu_tests.py --out work/cpu-test-001
```

For a live terminal demonstration with Enter to reboot and fresh evidence each time:

```sh
bash scripts/demo_cpu.sh
```

This builds and boots our own 32-bit supervisor tests under software emulation. Choose a new evidence directory for each run. [Results and limitations](docs/23-aarch32-cpu-tests.md). It is not an iPhone OS boot or a PinePhone flash image.

Build and run the first shared ARM64 boot Image on QEMU `virt`:

```sh
python3 scripts/run_arm64_boot_probe.py --out work/pinephone-arm64-probe-next
```

The generated `Image` is an early serial diagnostic with a PinePhone FDT/UART path. [Its result and physical-test requirements](docs/26-pinephone-boot-probe.md) distinguish the QEMU run from the physical PinePhone marker. The [partial QEMU contract machine](docs/27-pinephone-qemu-platform.md) exercises that same Image plus AArch64 and AArch32 IRQ diagnostics through the PinePhone DTB. It currently models selected UART0, GPIO and GIC register windows on QEMU `virt` foundations.

Generate inspectable, original test inputs:

```sh
mkdir -p work
python3 -m applehv fixture --out work/synthetic
python3 -m applehv inspect-ipsw work/synthetic/synthetic.zip
python3 -m applehv inspect-macho work/synthetic/synthetic.macho
./build/applehv-lab > work/trace-a.jsonl
./build/applehv-lab > work/trace-b.jsonl
python3 -m applehv compare-traces work/trace-a.jsonl work/trace-b.jsonl
```

`fixture` and evidence outputs refuse to overwrite existing destinations. Choose a new directory for another run.

## Architecture and initial target

```text
Current development route
  Linux process -> external QEMU-iOS / TCG
                -> modeled N45AP / S5L8900
                -> iBoot -> Apple kernel -> Apple userspace

Requested native target, partially exercised in QEMU
  A64 ROM -> board SPL -> TF-A BL31 -> U-Boot
          -> reviewed AArch32 bootstrap -> ported XNU / A64 drivers
          -> original iPhone OS userspace

Optional earlier research, not implemented
  board firmware -> AppleHV EL2 -> modeled Apple device -> Apple OS
```

The reference guest is iPod touch 1G / N45AP with upstream prepared build `3A101a`. The intended compatibility target is iPhone firmware on an iPhone machine, beginning with iPhone 1G / M68AP and exact build `4A102` (1.1.4). Its archive, bootloader, device tree, kernel and root filesystem have been inspected locally. Normal M68AP iBoot reaches serial/display initialization after a traced SYSIC epoch correction. Separately, the native M68AP preservation profile now reaches stock iPhone userspace and the activation screen in the partial PinePhone QEMU model; the user confirms touch on its physical activation screen and full recovery integrity passes; further acceptance is tracked in [Chapter 91](docs/91-pinephone-m68ap-profile.md). See [the experiment record](docs/20-iphone-1g-4a102.md). The N45AP run is a comparison baseline, not evidence that an iPhone image boots. Candidate profiles are not a firmware support list.

The native route requires a kernel/driver port and preservation of the userspace ABI; a complete source tree for the selected ARM kernel has not been established. AArch32 support also requires specific ARMv6 compatibility checks. Linux remains useful on the development computer. Neither a Linux application nor a bare-metal virtual machine satisfies the requested native target.

## Documentation

The [next-target firmware study](docs/121-next-ios-target-feasibility.md) ranks
iOS 6.1.x, 10.3.4 and 12.5.7 using actual compositor, keybag and CPU/MMU evidence.
It recommends 3GS 6.1.6 as the next research candidate; 7E18 remains the primary
profile.

The current [1.1.4 iPod comparison](docs/24-ipod-1g-4a102.md) records storage preparation, the setup-seeded home screen, software MBX rendering and touch input. [Setup research](docs/25-legacy-device-setup.md) records a cable-present boot and one completed guest-produced USB device-descriptor request. Host enumeration, the normal lockdown setup exchange and durable settings remain open.

The [PinePhone QEMU platform contract](docs/27-pinephone-qemu-platform.md) records the shared Image boot and AArch64/AArch32 timer IRQ tests through modeled A64 UART0, LED and GIC addresses. An [AArch32 FIQ test](docs/32-a53-fiq-timer-route.md) demonstrates physical timer delivery through the exception route XNU's decrementer expects. The [measured XNU handoff](docs/28-pinephone-xnu-entry.md) runs the unchanged 4A102 kernel entry to its first ARM1176-specific fault. The [live Apple tree capture](docs/29-live-apple-device-tree.md) shows which CPU clocks iBoot fills before handoff. A [private console diagnostic](docs/31-pinephone-xnu-console-diagnostic.md) obtains early kernel text after temporary staged-memory substitutions; the later [A53 timer handoff](docs/33-a53-timer-xnu-handoff.md) and [deferred-clock SGI run](docs/34-a53-xnu-deferred-clock-irq.md) reach XNU's FIQ, IRQ and clock path through IOKit startup. [Power](docs/35-pinephone-xnu-power-and-storage-gate.md) and [storage-node isolation](docs/40-pinephone-xnu-storage-isolation.md) record earlier IOKit barriers. A longer trace and the [native calendar experiment](docs/43-pinephone-native-calendar.md) identify two finite RTC waits and replace them with real calendar reads; XNU now waits for its root disk. The [MMC0 slice](docs/36-pinephone-qemu-microsd-contract.md), [AArch32 sector probe](docs/37-pinephone-a32-mmc-sector-probe.md) and [synthetic GPT probe](docs/39-pinephone-a32-mmc-gpt-transport.md) establish repeated QEMU microSD reads outside XNU. The [IOStorageFamily 1.5.2 contract](docs/38-xnu-933-storage-adapter-boundary.md) and [verified vtable suffix](docs/41-4a102-block-device-vtable.md) identify the XNU driver surface. None of these results establishes a native OS boot.

Start with [the documentation index](docs/00-index.md), then [research corrections](docs/02-research-and-corrections.md), [virtualization feasibility](docs/04-virtualization-feasibility.md), and [the roadmap](docs/15-roadmap-and-acceptance.md).

The [MMC0 persistence experiment](docs/42-pinephone-mmc-persistence.md) extends the original transport to writes and fresh-process readback. The [legacy completion bridge](docs/44-legacy-storage-completion-abi.md) checks the ARM and Thumb callback boundary needed by the next XNU block driver. The private XNU diagnostic also supports `--live-uart` for a separate verbose terminal, bounded to 30 seconds. The [native MMC adapter](docs/45-pinephone-native-mmc-storage.md) now reaches GPT discovery and `BSD root: disk0s1`; the original fixture has no HFS filesystem. The [real HFS root-volume experiment](docs/46-pinephone-hfs-root-mount.md) now completes the mount routine and reaches a subsequent platform handshake wait.

The repository includes machine/peripheral research inventories, a host specification, register contracts for the synthetic lab, CLI documentation, QEMU integration instructions, test strategy, risk register, security and licensing boundaries, architecture decisions, and a prioritized issue backlog. [Validation results](docs/19-validation-report.md) separate compiled, executed, reported, and untested work.

## Repository map

```text
applehv/                  Python CLI, manifests, inventory, launch plans
  data/                   machine candidates and pinned QEMU reference
apps/                     native synthetic lab and read-only host probe
core/                     portable C bus, clock, synthetic devices
include/applehv/          public C contracts
platform/                 host contracts and freestanding probe source
specs/                    machine-readable specifications and research gaps
scripts/                  explicit build, source-bootstrap and audit tools
integrations/             external source pins and replayable local changes
tests/                    offline C and Python tests; no Apple material
sources/                  primary-source registry
backlog/                  prioritized implementation issues
docs/                     design, research, development and validation
  adr/                    architecture decision records
.github/                  CI and contribution templates
```

## External implementation boundary

The QEMU reference starts at `devos50/qemu-ios`, branch `ipod_touch_1g`, commit `501c85c4f8a3503965e38d5d4f30a02c4bc9171c`. Ordinary clones live under ignored `vendor/`. [The external source manifest](integrations/README.md) records all eight local source pins, the modified QEMU, NAND-generator and XPwn commit IDs, and tracked patch series to reproduce their implementation trees. These third-party patches retain their own licensing boundaries; the scaffold does not link QEMU device models into the portable core.

No Apple firmware, decryption keys, Apple-derived patches, activation workarounds, ROM dump utility, or bootable PinePhone disk image is distributed. Use only inputs you are entitled to use, in isolated experiments. Start with [the QEMU integration guide](docs/12-qemu-integration.md), not guessed firmware commands.

The [native IRQ registration follow-up](docs/47-pinephone-native-irq-registration.md) fixes a measured interrupt storm and adds structural Apple-tree dependency checks. It does not establish native Samsung peripheral support.

The [native software AES follow-up](docs/48-pinephone-native-software-aes.md) advances the private PinePhone diagnostic into original userspace execution. It retains explicit errors for unavailable device keys.

The [native writable-storage follow-up](docs/49-pinephone-writable-storage.md) mounts `/private/var` and reaches launchd `BOOT_TIME` in the partial PinePhone QEMU diagnostic. The second boot passes strict write correlation and reads back 53 sectors saved by the previous boot. Application-settings persistence remains untested. The [XNU source survey](docs/50-xnu-source-options.md) compares public desktop code and community ARM ports against the measured 933 kernel.

The [native framebuffer follow-up](docs/52-pinephone-native-framebuffer.md) adds an opt-in guest-RAM scanout and demonstrates real XNU verbose text, filesystem mount messages and launchd startup in a visible QEMU window.
