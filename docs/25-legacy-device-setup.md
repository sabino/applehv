# 25. Legacy device setup after the first rendered screen

AHV-004, 24 September 2026 UTC. Target: N45AP iPod touch 1G, iPhone OS 1.1.4 / 4A102. The original work in this chapter researched the transport path; no host-delivered activation or setup exchange was performed.

Later isolated data-volume experiments seeded lockdownd's own setup values and reached an interactive home screen without completing this USB transport plan. That debugging result is recorded in [Chapter 24](24-ipod-1g-4a102.md). The normal host-delivered lockdown exchange and M68AP iPhone activation remain open; the historical observations below describe the earlier unseeded runs.

## What the running guest says

The MBX work described in [Chapter 24](24-ipod-1g-4a102.md) reaches SpringBoard's stock connect-to-iTunes screen. SpringBoard and lockdownd are both alive. A read-only inspection of visible run 018, using its process page tables, confirms that SpringBoard's cached `ActivationState` is `Unactivated`. Its `BrickState`-derived blocking flag is true. These names are from the guest; “BrickState” here is a software setup gate and does not mean the emulated hardware is damaged.

Ghidra successfully imported/decompiled SpringBoard. Its setup method obtains both values through the normal local lockdown API. A live read of the bound key objects confirms the key names. The detailed derived analysis and memory addresses stay in ignored `work/mbx-research-001/` and `work/ipod-4a102-run-018/setup-state-002/`. The guest was briefly paused for coherent reads and resumed in a finally block. No guest RAM or disk was edited by these inspections.

## Historical tools and what they actually do

| Reference | Observed mechanism | Usefulness here |
| --- | --- | --- |
| PwnageTool | The team's April 2008 announcement explicitly discusses firmware 1.1.4 | Confirms jailbreaks predate 3.1.3; does not establish a working normal activation path for this emulator |
| xpwn at `20c32e5c12d1b22a9d55a59a0ff6267f539b77f4` | Custom firmware builder; its iPhone 2.0 bundle labels a patch to `usr/libexec/lockdownd` as Phone Activation | Historical implementation reference. This is a binary modification path, distinct from iTunes protocol setup. The checked bundle tree has no 4A102 bundle. Our work has used its HFS utility only |
| checkn1x / checkra1n | checkn1x boots a Linux image containing checkra1n. The checkra1n team's support range is A7–A11 and iOS 12.0–14.8 | Does not support S5L8900 or iPhone OS 1.1.4, and is a jailbreak environment rather than the normal activation client |
| idevicerestore | Performs firmware restore, including recovery/DFU and restore-service stages; its device table recognizes `iPhone1,1` / `m68ap` / S5L8900 | Useful source for a later restore-mode USB reference, but does not activate a booted guest. A reported iPhone 2G 3.1.2 attempt reached `restored` then failed during ASR filesystem transfer, so recognition is not proof of a successful restore |
| libideviceactivation at `9ca1851a499854033bbaf5f1f7c9b13b93cc7c8e` | Connects to lockdown, queries state, and implements activation through Apple's web service; also provides a separate legacy `itunes` operation | Stronger reference for normal host/device communication. The legacy operation sets `iTunesHasConnected` through lockdown's SetValue request after opening a session |
| Stock 4A102 lockdownd | Its SetValue handler recognizes iTunesHasConnected=true and calls its normal setup-state transition for a non-phone device | Confirms the legacy request applies to this iPod. The transition clears BrickState and posts a notification; the request has not yet been delivered end-to-end |

Primary sources: [PwnageTool 1.1 announcement](https://wikee.iphone-dev.com/news%3Apwnage1dot1_announcement), [xpwn bundle](https://github.com/planetbeing/xpwn/blob/20c32e5c12d1b22a9d55a59a0ff6267f539b77f4/ipsw-patch/FirmwareBundles/iPhone1,1_2.0_5A347.bundle/Info.plist), [libideviceactivation tool source](https://github.com/libimobiledevice/libideviceactivation/blob/9ca1851a499854033bbaf5f1f7c9b13b93cc7c8e/tools/ideviceactivation.c), and [project description](https://github.com/libimobiledevice/libideviceactivation). The public tool's support for legacy APIs is not proof that today's service will accept this synthetic device or exact 1.1.4 request. No server request was made.

Additional primary sources: [checkn1x README](https://github.com/asineth0/checkn1x), [checkra1n support statement](https://github.com/checkra1n/BugTracker/issues/1), [idevicerestore README](https://github.com/libimobiledevice/idevicerestore), [libirecovery device table](https://github.com/libimobiledevice/libirecovery/blob/master/src/libirecovery.c), and the [reported iPhone 2G restore attempt](https://github.com/libimobiledevice/idevicerestore/issues/703). That attempt's USB log is a possible comparison trace for S5L8900 endpoint and mux behavior, but it is from 3.1.2 on physical M68AP hardware; it cannot establish 4A102 N45AP register behavior. No real-device identifiers from that log are needed in local fixtures.

Cycorder also predates 3.1.3: its author's [changelog](https://cydia.saurik.com/info/cycorder/changelog.html) lists releases on 5 and 7 September 2008. That dates the app but does not establish which firmware the user previously ran it on.

## Exact-build confirmation

Ghidra analysis of unchanged 4A102 lockdownd completed successfully. Decompilation and instruction inspection establish the path: after an accepted SetValue in the default domain, the iTunesHasConnected key with a true Boolean calls the daemon's normal setup-state routine. That routine first tests whether the device class is iPhone; for a non-phone device whose BrickState is true, it stores false and posts a notification. Thus there is a concrete stock iPod setup transition to test. This transition does not itself change ActivationState to Activated, and it is not evidence that an iPhone can complete activation the same way.

The remaining uncertainty is runtime transport and the resulting SpringBoard behavior, not merely whether the key exists. Full private decompilation/disassembly evidence is retained in the research directory. No binary or state was patched.

## Cable-present diagnostic, 24 September 2026 UTC

On local QEMU branch `applehv/4a102-usb`, commit `374e9c2`, a startup-only `usb-cable=on` machine option now presents the same cable state through PMU MBCS1 bit 0 and DWC2 GOTGCTL B-session-valid bit 19. The disconnected default remains available. A synthetic QTest checks both readings and rejects a guest write to the hardware-owned session bit. USB register and endpoint traces can be enabled separately.

The first cable-present guest runs (021 and 022) stopped before launchd. A read-only paused-register inspection placed the CPU in the unchanged 4A102 `AppleS5L8900XPowerController` routine, polling SYSIC STATE at offset `0x14` for domain bit 9 to clear after a write to ONCTRL at `0x0c`. The QEMU SYSIC implementation had stored that ONCTRL value directly as STATE, so the bit could never clear. The corrected model clears selected gated-domain bits on ONCTRL and sets them on OFFCTRL, preserving unrelated bits. The fourteen-domain limit and polarity agree with the exact kernel routine and the [S5LBox power model](https://github.com/j0shua-SYSON/S5LBox/blob/main/core/src/soc/power.c). A synthetic MMIO test checks gate, ungate, unrelated domains, range masking and read-only STATE.

With this fix, bounded run 023 entered launchd, SpringBoard and lockdownd. The stock guest reported `AppleUSBCableDetect 1`, registered AppleUSBMux, logged `cable is connected, starting stack`, and armed OUT endpoint 0 with DMA address `0x08baa740` and transfer register `0x80040`. Its QEMU trace contains 174 USB writes, 134 reads and seven endpoint-state observations; runs 020–022 had no endpoint observations. The final screenshot still shows the stock connect-to-iTunes screen. Later power management stopped the USB stack and entered sleep during the 75-second idle run. No host setup packet, device descriptor, USB multiplexing or lockdown exchange occurred. The diagnostic therefore establishes a guest controller initialization path, not activation or enumeration.

A follow-up local QEMU commit `a6d3fbd` adds QMP diagnostic inputs for a host USB bus reset and one eight-byte endpoint-0 SETUP packet. The latter uses the guest-programmed DMA address and raises the normal endpoint interrupt; it does not supply a descriptor or other guest reply. Synthetic QTest verifies a real RAM write, interrupt and acknowledgment, plus rejection of malformed input, disconnected/unarmed state, invalid DMA including MMIO, and a second packet before rearm. Core soft reset no longer fabricates a USB bus reset. The test sends no guest CPU instructions and does not establish enumeration.

Bounded stock runs 024 and 025 exposed the next gate. In run 025, a host bus reset was delivered after the guest registered its USB functions. The guest handled it and rearmed OUT endpoint 0, but `PCGCCTL` remained `0x3`. The diagnostic SETUP API correctly refused a transfer while the controller was clock gated. The exact 4A102 kernel and QEMU trace establish this sequence; the [Intel DWC2 register description](https://www.intel.com/content/www/us/en/programmable/hps/agilex5/topics/register_intreg_PCGCCTL.html) identifies these low bits as clock/power controls for a related controller revision. QEMU also logs unhandled USB PHY register offset `0x18` reads/writes during boot. The relationship between that PHY access, clock state and this S5L8900 revision remains to be determined; treating the clock as on would manufacture progress. No device-generated descriptor has been observed.

The follow-up core-reset and IRQ experiment is recorded in [the USB IRQ validation](../validation/ipod-4a102-usb-irq-2026-09-24.json). PHY tracing in run 026 established that the guest writes `PCGCCTL=3` before resetting the USB core. QEMU previously changed only `GRSTCTL` on that reset. The model now resets controller registers, endpoints and FIFO state, leaving the core clock ungated; it does not manufacture a host bus reset. In run 027, the stock guest received a host bus reset and the diagnostic SETUP DMA succeeded, but the guest did not acknowledge the SETUP interrupt.

The exact unmodified N45AP and M68AP 4A102 device trees both assign `usb-otg` to VIC interrupt **19** and `clcd` to **13**. QEMU had wired both to 13. Run 028 measured the pending USB interrupt on VIC 13 while the endpoint remained unacknowledged. After routing USB to 19, run 029 observed the real guest read and acknowledge `DOEPINT0=0x8`, then rearm OUT endpoint 0. The request was a standard device-descriptor GET_DESCRIPTOR SETUP packet (`80 06 00 01 00 00 12 00`). No IN endpoint transfer was queued and no descriptor bytes were returned. This is guest execution through interrupt acknowledgment, **not** enumeration. The private device-tree files and full run traces remain in ignored `work/`; only hashes and observations are retained in validation. The [iPhone 3G iBoot IRQ inventory](https://theapplewiki.com/wiki/IBoot_IRQs) independently labels IRQ `0x13` (19 decimal) as USB on another S5L8900 board. The USB PHY register `0x18` meaning remains unresolved, but it did not block this interrupt test.

## Guest-produced device descriptor, 24 September 2026 UTC

Run 029 showed why acknowledging SETUP was insufficient: the diagnostic DMA wrote eight bytes but left `DOEPTSIZ0=0x80040` unchanged. A DMA-based device driver can calculate transfer progress from the remaining size; the [Linux DWC2 gadget implementation](https://github.com/torvalds/linux/blob/master/drivers/usb/dwc2/gadget.c) uses this register for its OUT completion accounting. This is a comparable controller implementation, not proof of the exact Apple driver's logic. The QEMU model now decrements the EP0 OUT byte count from 64 to 56 and its packet count from one to zero when delivering SETUP.

With only that register correction, a fresh unchanged 4A102 guest in run 030 queued `DIEPTSIZ0=0x80012` and guest DMA address `0x08bc8000`: an 18-byte IN response to the host's device-descriptor request. The diagnostic host path now reads one bounded EP0 IN packet from guest DMA, returns its bytes as hex, and signals IN transfer completion. Run 031 returned an 18-byte device descriptor beginning `12 01 00 02` and the guest acknowledged `DIEPINT0=1`. No descriptor bytes were synthesized by the host.

The same path now accepts one bounded EP0 OUT packet, including the zero-length status stage. In run 032 the host consumed the guest descriptor, sent an empty OUT packet, and the unchanged guest acknowledged `DOEPINT0=1` then rearmed OUT endpoint 0. Synthetic tests reject malformed host packets, unarmed endpoints, disconnected/clock-gated devices and invalid DMA addresses, and check transfer-size residue, data bytes, interrupt routing and W1C acknowledgment. The private evidence and exact source/binary hashes are indexed in [the EP0 validation record](../validation/ipod-4a102-usb-ep0-2026-09-24.json). This establishes **one device-descriptor control request** through all three stages. It does not establish SET_ADDRESS, configuration, USBMux, lockdown or device setup.

## Missing transport

The current QEMU model still has no usable cable connection to host iTunes or libimobiledevice. Inspection of `hw/arm/ipod_touch_usb_otg.c` at the earlier QEMU local commit `fc03af2` showed:

- The TCP USB connection code is commented out.
- IN/OUT endpoint enable handlers did not move transfer data. The new QMP diagnostic tokens move one bounded EP0 packet at a time; no general USB host or nonzero endpoint transport exists.
- The receive-status FIFO returns zero with an explicit TODO.
- The board maps only a 0x1000 register aperture, while FIFO address cases in that model lie beyond it.

Thus an installed host utility cannot currently reach the guest's lockdown service. Host USB passthrough of a physical device also would not implement this guest peripheral's missing device-to-host path.

## Next bounded acceptance sequence

1. Preserve the current rendered setup boot and its private work copies.
2. Extend the diagnostic host from one complete EP0 packet to a bounded sequence: SET_ADDRESS, short configuration-descriptor read, full multi-packet configuration read and SET_CONFIGURATION. Confirm guest-generated responses, state, packet accounting and status stages after each request. Retain the unknown PHY `0x18` behavior as a separate question.
3. Turn the proven control transactions into a real host transport with USBMux and nonzero bulk endpoints, then demonstrate enumeration through a normal host client.
4. Obtain a read-only lockdown GetValue response for product/build and setup state. This is the first useful end-to-end acceptance test; it requires no activation server, credentials or patch.
5. On a separate work copy, exercise the ordinary legacy iTunes setup exchange confirmed in the exact daemon. Observe whether BrickState clears and SpringBoard reaches home. Treat server activation as a separate requirement if the guest asks for it.
6. Verify input, keyboard editing and persistence across a full process restart. A read-write data mount alone does not prove persistence; NAND write/read behavior still needs repair.

No firmware patch, fake activation record, real-device identity reuse or activation-bypass workflow was added. The normal setup path remains the implementation target under the repository instructions. M68AP iPhone activation and phone hardware can have additional requirements; an iPod setup result will not establish them.
