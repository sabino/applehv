# 55. Native graphics startup dependencies

AHV-020 now has measured startup waits for the display and graphics providers. They precede a usable graphical session. This narrows the native driver work; it does not implement the PinePhone panel or GPU.

## Executed debugger capture

A headless, snapshot-backed run installs one-shot hardware breakpoints at the original CLCD and MBX startup checkpoints. Actual AArch32 registers are read through the monitor because this QEMU build's AArch64 GDB register packet is not a reliable representation of the running 32-bit guest. Each observation records its CPU PC, object and thread, rather than relying on the debugger's displayed PC.

The first capture was incomplete: a second QMP client overlapped debugger control and runner shutdown. It is retained as a failed coordination control. Shared `IOMobileFramebuffer` return points also caught a different framebuffer object; those returns cannot be assigned to CLCD. The second run avoids both problems by observing the derived CLCD methods and performing thread capture after debugger disconnection. It completes the paused process/kernel-thread snapshot and QMP shutdown in 44.50 seconds, with unchanged input and backing-card hashes. The debugger's 35-second deadline expires because downstream breakpoints are not reached; that is a bounded observation, not successful driver startup.

| Measured path | Observed result |
| --- | --- |
| CLCD core-surface lookup | Returns a nonnull provider. |
| CLCD interrupt-source creation and workloop attachment | Return a nonnull event source and zero attachment status. These do not prove physical IRQ delivery. |
| CLCD panel-enable function lookup | Waits in `IOService::waitForService` through `AppleARMFunction::withProvider`. The tree references the old `/arm-io/spi1/lcd0` provider. |
| MBX console information | Returns zero status and proceeds into hardware initialization. |
| Samsung bus startup | Waits for the function parent referenced by `function-power_gate`; its target node was omitted during earlier power isolation. |
| MBX and TVOut power requests | Wait on the same empty power-function slot in the bus provider. This is downstream of the bus startup wait. |

The MBX wrapper register/reset path has not been reached in this baseline observation. Exact-binary analysis identifies the controller's first hardware call as clock requests 0–2 followed by power request 0. The `AppleS5L8900XIO` parent is itself waiting for `function-power_gate`; MBX and TVOut then sleep on its unset function slot. Implementing more rendering commands or enabling a host GPU cannot resolve this service wait. Resolving the wait alone would not establish a working GPU: the native target still needs actual rendering and completion semantics.

## Power-capability control

A separate private tree copy adds the original `no-power-gate` property to `arm-io` and updates the matching boot-argument tree length. The original `AppleS5L8900XIO` path then reports power gating unsupported instead of waiting for the absent function parent. This is an explicit unavailable-hardware diagnostic, not a power-controller implementation. The stage report confirms the baseline Image, kernel, module, tree and boot arguments were unchanged. The derived copy changes only the tree and matching boot arguments; QEMU uses a snapshot of the same backing card.

The 70.43-second headless control run exits cleanly after a QMP pause and screen capture. Input and backing-card hashes are unchanged, and the UART contains no panic. Routine MMC transfer logging is disabled, so absence of write records does not establish absence of guest writes. It logs `AppleS5L8900XIO::start took 6066 ms`, which the baseline never reaches. The MBX startup thread has also advanced past the power-function wait: its captured stack is inside the MBX reset/TA-context routine called from hardware initialization. That is a measured change in execution path, but the capture does not show the reset routine returning, MBX device publication, a rendered command, or a graphical session. The CLCD startup thread is still in the untimed `function-lcd_enable` parent lookup. TVOut has moved from the shared power-slot sleep to another AppleARMFunction wait, whose required function is not established by this capture.

The control's framebuffer contains native verbose XNU text. Its pixel hash differs from the earlier captures; that difference alone is not evidence of graphical presentation. At the 70-second snapshot SpringBoard has one thread and has not completed the observed five-thread startup from the separate 94-second baseline, but those captures have different deadlines and are not a controlled progress comparison. The result is limited to bypassing the measured missing-power-function wait and exposing the next native dependencies.

## SpringBoard stack capture

A separate 90-second headless run captures the saved main-thread user stack using physical reads of that task's page tables. It verifies reciprocal task/thread ownership, the pmap's virtual/physical table relation, user-address bounds, a resident small-page descriptor and agreement with the kernel's encoded shadow PTE. Reads stay in confirmed guest RAM and within one bounded stack page. No TTBR, guest register or memory is changed and no guest helper is called.

The capture succeeds, including the frame chain above `pthread_cond_wait`; it does not require SpringBoard to be the current CPU task. This run ends after 94.17 seconds including capture, retains the existing five-thread process state, and preserves the snapshot backing card. Exact addresses and stack contents remain private.

Exact-library symbolication identifies the caller chain as IOKit's HID session/runloop initialization, `IOHIDSessionOpen`, `IOHIDEventSystemOpen`, SpringBoard's multitouch initialization in `applicationDidFinishLaunching:`, and UIKit application startup. The main thread waits for its HID session worker's runloop-ready condition. That worker must register its HID and display services before signaling the condition; the session's service set is already nonempty when this path is entered. A separate SpringBoard worker waits in an ambient-light-sensor I2C call, but its user stack was not captured. The exact signaler is known from the IOKit binary; whether that I2C worker is the signaler delayed during service registration remains unproven.

## Native display interface requirement

Inspection of the exact GraphicsServices binary identifies a class-matching lookup for `AppleH1CLCD` in its heartbeat/VSync setup, with `AppleMX31IPU` fallback; the TV path tries `AppleH1TVOut` first. The selected service is passed to `IOMobileFramebufferOpen`, then used for VSync notifications. A generic framebuffer's pixels or registry name alone do not establish this compatibility. The native adapter must satisfy the relevant class matching, user-client, surface and completion interfaces; validation must use the original client.

This is a bounded finding about GraphicsServices' heartbeat path. It neither inventories every graphics client nor proves that class matching alone is sufficient. It supports a driver/interface adaptation shared by applications, without per-app changes.

## Next acceptance

Identify whether the MBX reset/TA-context routine completes after the explicit unsupported-power diagnostic, and resolve CLCD's function-parent dependency through a real native display interface. Capture the HID worker's user stack alongside its I2C kernel stack before attributing SpringBoard's main wait to that sensor. Continue toward a native display adapter with correct service discovery, buffer ownership, presentation and VSync behavior, then integrate the software renderer and input. Physical A64 display/panel bring-up and later Mali acceleration remain separate gates.

## Current PinePhone boot and display map, 28 September 2026

The 24 MHz physical bundle reaches launchd's HID and power-client startup
milestones in about 30 seconds, and its timed BSD reboot later returns to
Jumpdrive. `BOOT_TIME` is an unreliable console marker: matched physical
runs reached those same milestones with and without that printed line. The
headless variant only clears the A64 PH10 backlight-enable latch after the
bootloader's Apple logo; this reduces light and does **not** provide XNU
with a panel driver, scanout handoff, graphics surface, VSync or touch
service. Physical UART reports `AppleMBXDevice::start(AppleMBXController)
<1>`, but no rendered SpringBoard frame or completed display session is
observed. See
[chapter 82](82-pinephone-power-and-hfs-integrity.md) for the physical limits.

| Boundary | Evidence now | Smallest useful next check |
| --- | --- | --- |
| Native display discovery | The original CLCD driver waits for the missing old-Samsung `function-lcd_enable` parent under `/arm-io/spi1/lcd0`; GraphicsServices later seeks `AppleH1CLCD` or fallback `AppleMX31IPU`. | Measure the CLCD service wait on the current fast-clock tree, then publish a compatible native display service only when it can satisfy the original framebuffer user-client contract. |
| Graphics controller | The previous `no-power-gate` QEMU control moved MBX past the missing power function into reset/TA-context setup. It did not prove reset completion or command execution. | Capture a bounded return from reset/TA-context and the provider's publish state; implement a software presentation path before relying on Mali. |
| Physical A64 scanout | The Apple logo is pre-kernel. The current XNU module changes PH10 only; no A64 DSI/TCON0/DE driver or XNU framebuffer handoff is in this boot bundle. | Bring up a stable panel test pattern and changing frame counter with explicit cache/DMA ownership, then attach the native service. The pinned NuttX source sequence in [chapter 56](56-pinephone-display-source-map.md) is a hardware reference. |
| SpringBoard input startup | The saved SpringBoard main stack waits in `IOHIDSessionOpen` while its HID session worker initializes. Another worker waits in ambient-light I2C; their causal relation is unproven. | Capture the HID worker's stack and service-registration state in the same paused run, then provide the required HID events and touch backend. |
| Daemon logging | The data volume lacked `/private/var/logs`, causing BTServer path errors and crashreporterd's `/Library/Logs` message. The staged directories survived a physical boot to `BOOT_TIME`; UART had no missing-path error, BTServer wrote `stderr`, and post-run fsck exited 0. | Track daemon restarts and SpringBoard's wait independently of the repaired paths; the log fix did not produce a graphical session. |

The display and input waits are distinct. Clearing the log errors or
turning off the backlight does not unblock `IOHIDSessionOpen`, CLCD service
lookup, or graphics presentation by itself.

## Tooling and verification

The raw device-tree insertion helper preserves unrelated records and padding;
its [contract](../specs/guest/device-tree-property-insertion.json) rejects
ambiguous targets, replacement and size/count overflow. Four original synthetic
tests cover these boundaries. The original dependency study passed 7 CTest
cases and 191 Python tests without physical access; the current repository
passes 24 CTest cases and 391 Python tests. [Compact run evidence](../validation/pinephone-native-graphics-dependencies.json)
records the earlier bounded captures. The later physical observations are
recorded in [chapter 82](82-pinephone-power-and-hfs-integrity.md).

[Chapter 56](56-pinephone-display-source-map.md) maps existing PinePhone panel
and input implementations to the separate physical backend work.
