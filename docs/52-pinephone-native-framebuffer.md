# 52. Native XNU framebuffer and visible boot console

Historical experiment record. Later physical results supersede statements
about absent interaction or clean reboot; see [display](59-native-display-service.md) and [touch](85-pinephone-touch-gate0.md)
and [current status](51-project-status.md). Per-run limits below still apply
to those experiments.

AHV-020 now shows text rendered by the real 4A102 XNU console in the partial PinePhone QEMU machine. The visible quiet-storage run reaches both HFS mount messages, launchd `BOOT_TIME`, and later service output. This is a native-port diagnostic running under PC QEMU TCG; no physical PinePhone display, touchscreen or SpringBoard session is validated.

## Display contract

The opt-in machine property `framebuffer=on` creates a QEMU graphic console scanning actual guest RAM at physical `0x57e00000`. The existing boot handoff supplies 320 by 480 pixels, 32-bit XRGB, pitch 1280. The full 614400-byte range must fit modeled RAM. Initialization rejects inadequate RAM, and the property cannot change after creation. Default-off leaves existing contract probes unaffected.

The QEMU implementation uses existing framebuffer memory-section and dirty-display helpers. It converts little-endian B/G/R/X bytes to the display surface. It contains no host-generated boot messages or UART overlay. This is a fixed framebuffer handoff; it does not emulate A64 display-engine registers, DSI, the PinePhone panel, clocks or backlight. Those remain physical board work.

The source remains GPL-family QEMU code in the external checkout and tracked patch 0021. Local QEMU commit `497e1f81f860cdfee308f72e0814231aa62d0180`, tree `49cb0b850ca5e004dc4439915f9e9346d2694cbb`, and the integration lock preserve it independently of the scaffold's original MIT code.

## Real guest controls

The first 90-second headless run retained `serial=1` and graphics `display=1`. It still reached userspace but the framebuffer remained black. Exact-kernel Ghidra inspection found that `serial` bit zero selects the serial console in ARM VM initialization, while `PE_create_console` selects graphics or text initialization from the handoff's display field.

A second snapshot run used `serial=0`, `display=0`, and `-v`, keeping the kernel/module bytes unchanged. A QMP screenshot then showed original XNU console text for actual storage requests. This is guest-rendered text; the display model merely reads the resulting pixels. The first screenshot was taken while the guest was running and contains a partly rendered line, not a stable-frame guarantee. Its storage-log boundary search did not apply because those logs had moved to the video console.

The original MMC builder now accepts `--quiet-transfers`. By default it retains full tracing for sector evidence. Quiet mode removes only routine request, descriptor, checksum, success-completion and queue-depth tracing; errors, capacity and service-start messages remain. It changes neither the bindings ABI nor transfer/completion behavior. Quiet logs cannot be used as input to the detailed write-evidence checker.

The live GTK run uses the quiet module and the original XNU text renderer. Screen captures show both HFS mounts, launchd `BOOT_TIME`, mDNSResponder startup and remaining service errors. It uses a snapshot overlay over the retained working card. That run's separate terminal shows serial/kprintf diagnostics; it is not a byte-for-byte mirror of the primary video console. Both windows were subsequently closed at the user's request. The later [console tee](53-native-console-capture.md) captures the selected video-console character stream in headless runs. Runtime paths and process identifiers are recorded privately, not as reusable firmware configuration.

## Checks and reproduction

```sh
python3 scripts/check_pinephone_framebuffer.py \
  --qemu vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64
python3 scripts/build_pinephone_xnu_mmc.py \
  --quiet-transfers --out work/mmc-quiet-next
make test
python3 scripts/external_source.py verify qemu-ios
python3 scripts/audit_repo.py
```

The synthetic framebuffer runner tests red/green/blue/white/black pixels, dirty refresh, default-off behavior, immutable configuration and insufficient-RAM rejection. These synthetic runs execute no guest CPU. Separate native captures establish actual kernel text output. The original-source suite passes 6 CTest cases and 185 Python tests; both normal and quiet MMC cross-builds pass. See [compact evidence](../validation/pinephone-native-framebuffer.json).

Next gates are a stable userspace session and the remaining display/input driver contracts, followed by physical A64 display bring-up. SDIO/Wi-Fi and service errors remain visible and unresolved; text output alone does not validate those devices or phone applications.
