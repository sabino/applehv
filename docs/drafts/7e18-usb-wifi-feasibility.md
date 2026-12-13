# 7E18 USB device mode and Wi-Fi feasibility

Research draft, 2026-10-03; status refreshed 2026-10-04. The physical 3.1.3 camera and reboot persistence now have owner acceptance and data-region readback. USB implementation is next after physical acceptance of the native shutdown fix (AHV035), following the owner's revised order. This draft is static inspection of private firmware and public primary sources. The research agent exercised no phone, UART, block device, staging, power control, or network driver. No Apple code, keys, or firmware are included. The [controller ABI follow-up](7e18-usb-controller-abi.md) resolves several of the original gaps below.

## Recommendation and order

Build an A64 MUSB **peripheral controller beneath the existing IOUSBDeviceFamily**, then use the stock AppleUSBDeviceMux and lockdownd services. Follow with the stock AppleUSBEthernetDevice if its policy can support a local link. USB networking is the cheaper first route to internet because 7E18 already contains its device function and networking integration. RTL8723CS needs a new SDIO controller binding, Realtek radio/firmware handling, and an IO80211 adapter; replacing only the original Marvell controller registers is insufficient.

Estimates below are engineering judgments for one developer familiar with the existing native platform. They are working days, include bring-up and relevant recovery tests, and assume legal firmware inputs and the current boot/display/storage infrastructure remain available. They are not measured schedules. Shared USB work is counted once.

| Rank | Work after camera acceptance | Estimated effort | First acceptance gate |
| --- | --- | --- | --- |
| 1 | Exact-build IOUSBDeviceController binding + A64 MUSB PIO + stock usbmux/AFC/syslog | 15–35 days total; controller/EP0 about 10–25, services another 5–10 | Real host enumeration, lockdownd ProductVersion 3.1.3, sustained syslog and AFC photo transfer |
| 2 | Stock Apple USB Ethernet local link, then laptop-to-phone routing | 5–15 additional days if stock policy cooperates | Bidirectional local IPv4 while AFC remains usable |
| 2b | Original CDC-ECM function + IONetworkingFamily adapter if stock tethering policy blocks rank 2 | 15–30 additional days instead | Host binds CDC Ethernet; native phone interface exchanges real packets |
| Optional | idevicescreenshot with an authentic matching developer service image | 1–3 days once the image/service and host compatibility are available; unavailable image is an independent blocker | Tool returns a valid image of the current panel UI |
| 3 | A64 MMC1 SDIO + RTL8723CS + native IO80211 integration | 40–90 days: SDIO 5–15, radio/firmware/MAC work 20–45, IO80211/authentication 15–30 | Real scan, WPA2 association to an owned AP, DHCP and traffic through Settings-visible Wi-Fi |

For rank 2, spend the first 2–3 days checking stock function enablement and reverse routing. If they require changing signed userland or fabricating a cellular/activation state, choose the original networking function instead. The local activation exception does not establish authorization for new USB authentication or tethering bypasses.

## Exact private input and reproducibility

The inspected build is `iPhone1,1_3.1.3_7E18`, XNU 1357.5.30, ARMv6. Repository-relative private inputs:

- `work/iphone1,1-3.1.3-7E18-20261002-001/decoded/kernel.independent.macho`, 7,942,144 bytes, SHA-256 `f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9` (recomputed during this research).
- `work/iphone1,1-3.1.3-7E18-20261002-001/root-catalog/tree/SUNorthstarTwo7E18.iPhoneOS/` (called **R** below): extracted stock root, not the modified hardware-run image.
- `work/iphone1,1-3.1.3-7E18-20261002-001/new-kernel-kexts-complete.json` and `dyld-cache-index-checked.json`: preserved extraction inventories. Archive provenance is also in `docs/103-iphone-3.1.3-and-boot-selector.md`.
- Existing Ghidra program `/kernel.independent.macho-f13200`, matching the kernel hash above. Only read/search/disassemble/decompile operations were used; no import, annotation, refresh, or save was requested.

Kext identities and matches below come from that kernel's `__PRELINK_INFO` OSUnserialize array at file offset `0x757000`, with `ID`/`IDREF` resolution. Loaded addresses come from `_PrelinkExecutable`; embedded stripped Mach-O text was inspected at its own loaded addresses. A desktop SDK header or a host-side IOUSBFamily interface is not proof of this ARM peripheral ABI.

## USB device stack already present in 7E18

| Bundle / version | Exact class or matching boundary | Finding |
| --- | --- | --- |
| `com.apple.iokit.IOUSBDeviceFamily` / `2.0.0` | `IOUSBDeviceController`, `IOUSBDeviceInterface`, `IOUSBDevicePipe`, `IOUSBDeviceDeviceConfiguration` | Peripheral family at `0xc0479000`; intended adapter boundary |
| Same family | `IOUSBDeviceUserClientIniter` on an `IOUSBDeviceInterface` with `USBDeviceFunction=PTP`; merges `IOUserClientClass=IOUSBDeviceInterfaceUserClient` | Stock PTP interface access through IOUSBDeviceLib plugin |
| `com.apple.driver.AppleSynopsysOTG2` / `1.0.0d1` | Personality named `AppleSynopsysOTG3`, class `AppleSynopsysOTGCore`, provider `AppleARMIODevice`, name `usb-otg,s5l8900x` | Core plus `AppleSynopsysOTGDevice` and `AppleSynopsysOTGHost`; existing controller is Synopsys, not A64 MUSB |
| `com.apple.driver.AppleS5L8900XUSBPhy` / `1.0.0d1` | Class of the same name, `AppleARMIODevice`, name `otgphyctrl,s5l8900x` | S5L PHY programming must be replaced with A64 PHY/clock/reset handling |
| `com.apple.driver.AppleUSBDeviceMux` / `1.0.0d1` | `IOUSBDeviceInterface`, `USBDeviceFunction=AppleUSBMux`, resource `IOBSD` | Keep the original device multiplexor |
| `com.apple.driver.AppleUSBEthernetDevice` / `2.0.0` | `IOUSBDeviceInterface`, `USBDeviceFunction=AppleUSBEthernet` | Native Ethernet function exists, at `0xc0654000` |
| `com.apple.iokit.IONetworkingFamily` / `1.8` | `IONetworkStack`, `IOEthernetController`, `IOEthernetInterface` | Existing BSD networking integration |
| `com.apple.iokit.IOUSBFamily` / `3.5.0a29` | Host USB family | Separate from the peripheral family above |

`R/System/Library/AppleUSBDevice/USBDeviceConfiguration.plist` selects `standardMuxPTPEthernet` for `iPhone1,1`: PTP; accessory audio/HID; PTP+Mux (default); and PTP+Mux+Ethernet. Stock identity is vendor `0x05ac`, product `0x1290`. These are configuration intentions, not an observed wire descriptor. Endpoint addresses, interface numbering, allocation, and actual advertised configuration count must be captured after the native stack publishes them. Keep any research serial/UDID synthetic. Preserve the caller-specific lockdownd `hw.machine` behavior: configd and the USB configuration bundle must continue seeing `iPhone1,1`.

### Controller ABI recovered from the exact kernel

`IOUSBDeviceController` derives from IOService. Its metaclass constructor at `0xc047e6f8` records object size `0x110`; its object vtable address point is `0xc0483e38`, metaclass object `0xc0485114`. `AppleSynopsysOTGDevice`'s constructor at `0xc048d43c` names that parent and size `0x174`; its object vtable address point is `0xc049a5fc`. Destructors and literal vtable references corroborate the address points.

The controller-specific suffix has 17 slots, starting at vptr offset `0x34c`. Fifteen base entries are pure virtual; `0x350` returns an unsupported status by default, and `0x38c` is an optional test-mode implementation. Names below are original descriptions guided by stock debug labels and inspected callers, not recovered C++ signatures or a ready-to-use header.

| Vptr byte offset | Stock device target | Observed purpose / remaining uncertainty |
| --- | --- | --- |
| `0x34c` | `0xc048cbc0` | Connect/disconnect controller to the bus (`goOnBus`) |
| `0x350` | `0xc048c5e8` | Command/debug dispatch; optional base implementation |
| `0x354` | `0xc0489aa0` | Accessory cable state |
| `0x358` | `0xc048987c` | Set/clear endpoint stall |
| `0x35c` | `0xc048b92c` | Abort endpoint requests |
| `0x360` | `0xc048ae60` | Submit/queue an endpoint request |
| `0x364` | `0xc0489b54` | Address handling before the status phase |
| `0x368` | `0xc0488d3c` | After successful SET_ADDRESS status completion; MUSB can apply its deferred address here |
| `0x36c` | `0xc048d5a4` | Connection speed: absent `0xffffffff`, full speed `1`, high speed `2` |
| `0x370` | `0xc048c8c8` | Assign endpoint IDs to a configuration |
| `0x374` | `0xc048c748` | Prepare configuration and transfer resources |
| `0x378` | `0xc048dc64` | Activate endpoint: address, transfer type, packet size, interval observed |
| `0x37c` | `0xc048d648` | Deactivate endpoint |
| `0x380` | `0xc048c728` | Queues normal/suspend power demand through the OTG core; distinct from the family bus-event boundary |
| `0x384` | `0xc048d4fc` | Query endpoint stall |
| `0x388` | `0xc0489980` | Reset endpoint data toggle |
| `0x38c` | `0xc0489a20` | USB test mode |

The non-isochronous request allocation is `0x30` bytes. Verified fields: endpoint address at `+0x00`, memory descriptor at `+0x04`, queue link at `+0x0c`, status at `+0x10`, timeout at `+0x14`, non-iso allocation byte zero at `+0x18`, synchronous ownership flag at `+0x19`, requested length at `+0x1c`, actual bytes transferred at `+0x20`, callback target at `+0x24`, callback function at `+0x28`, and callback parameter at `+0x2c`. Completion helper `0xc047e3c4` calls the callback with target, parameter, status, and actual transferred count; it releases asynchronous requests but leaves synchronous cleanup to the waiting path. Completion and abort detach queued requests before callbacks; short OUT packets can complete successfully with a partial actual count. The full iso union remains unsupported. See the follow-up for instruction-level evidence and descriptor-copy slots.

Stock submission prepares the IOMemoryDescriptor, queues the request, and completion path `0xc048b25c` completes the descriptor before the family callback. A64 PIO can satisfy this upper memory-descriptor contract without a hardware DMA engine. It still needs correct bounded copies, descriptor ownership, actual short-packet/ZLP handling, cache policy if DMA is added, and exactly one completion on success, timeout, abort, disconnect, or reset. Never signal success merely because a request was enqueued.

The proposed native binding should select this exact kernel hash, retain shared A64 controller code separately, and fail closed on unknown layouts. Do not emulate Synopsys register writes against MUSB. The follow-up identifies the family setup receiver, reset/suspend/resume slots, both address phases, and non-iso request count/ownership. Remaining major binding gaps are controller publication/workloop lifetime, configuration and pipe accessors, interrupt/timer execution context, and resource validation.

### A64 MUSB bring-up and resource constraints

The A64 device controller is at physical `0x01c19000` with a `0x400` register window; PHY is `0x01c19400`, interrupt GIC SPI 71 (GIC ID 103), with OTG bus clock/reset and PHY0. Linux uses the Allwinner A33 MUSB compatibility path. PinePhone's board tree explicitly selects peripheral mode. [A64 SoC tree](https://raw.githubusercontent.com/torvalds/linux/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi), [PinePhone board tree](https://raw.githubusercontent.com/torvalds/linux/master/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi).

Allwinner moves the MUSB common/indexed/FIFO registers. Upstream `sunxi.c` defines the translation, five nonzero endpoint numbers with IN/OUT FIFO entries, and PIO initialization; its DMA-controller creation returns null. Start with EP0 and bulk PIO. Work out FIFO capacity/allocation from the actual configuration before advertising PTP+Mux+Ethernet; simultaneous functions share the controller's finite endpoint/FIFO budget. Audio/HID configurations may require unsupported isochronous work and should be explicitly rejected until implemented. [Linux v6.12 Allwinner MUSB driver](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/sunxi.c).

Required state handling includes VBUS sensing/device-role selection, soft-connect, reset to address zero, indexed endpoint serialization, RX/TX/bus interrupt acknowledgment, EP0 setup/data/status phases, deferred SET_ADDRESS after status completion, endpoint stalls/toggles, backpressure, and disconnect cancellation. Linux demonstrates separate EP0 and bulk completion paths and reselects the indexed endpoint after callbacks. Treat these as hardware behavioral references, not Darwin interfaces. [EP0 implementation](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/musb_gadget_ep0.c), [Gadget request handling](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/musb_gadget.c).

DMA is a later throughput optimization. A correct PIO path is enough for the first service tests; whether its CPU load permits sustained camera preview and simultaneous transfer is a measured acceptance test.

### usbmux and laptop services

The current host usbmuxd recognizes the Apple product range and interface class/subclass/protocol `ff/fe/02`, requires two endpoints with opposite directions, and handles short transfers/ZLP boundaries. It scans configurations from the highest value downward; it may select the Ethernet composite instead of the plist's default PTP+Mux configuration. Capture that selection and expose only supported configurations through the native configuration policy. Do not presume that configuration 3 will be selected. [Host identifiers](https://raw.githubusercontent.com/libimobiledevice/usbmuxd/master/src/usb.h), [Host enumeration/transfer code](https://raw.githubusercontent.com/libimobiledevice/usbmuxd/master/src/usb.c).

The existing device mux supplies the framing and port connections; adding another mux implementation under it is unnecessary. lockdownd is reached at port 62078. Normal host negotiation, pairing, session setup, and service start remain required. Modern host TLS/certificate handling against this legacy userland is an untested compatibility risk; use an isolated compatible client if necessary, without weakening laptop-wide TLS policy. [Host mux protocol](https://raw.githubusercontent.com/libimobiledevice/usbmuxd/master/src/device.c), [libimobiledevice lockdown client](https://raw.githubusercontent.com/libimobiledevice/libimobiledevice/master/src/lockdown.c).

Stock `R/System/Library/Lockdown/Services.plist` contains `com.apple.syslog_relay` (`syslog_relay --lockdown`) and `com.apple.afc` (`afcd --lockdown -d /var/mobile/Media -u mobile`), both with AllowUnactivatedService. AFC is therefore a useful camera acceptance path for DCIM retrieval; this does not imply root AFC access. The launch daemon exists at `R/System/Library/LaunchDaemons/com.apple.mobile.lockdown.plist`.

**Stock screenshotr is absent.** The 22-service stock plist has no `com.apple.mobile.screenshotr`, and the extracted `/Developer` directory is empty. lockdownd knows developer ServiceAgents, but no matching image was inspected. idevicescreenshot's documented prerequisite is a mounted developer disk image; acquire/use an authentic matching service image if available, with its normal verification. USB transport alone cannot meet that acceptance test. Keep native framebuffer capture as the current diagnostic method until the service exists. [idevicescreenshot tool](https://github.com/libimobiledevice/libimobiledevice/blob/master/tools/idevicescreenshot.c), [Tool manual](https://github.com/libimobiledevice/libimobiledevice/blob/master/docs/idevicescreenshot.1).

## USB networking: probable cheaper first internet

The stock function is Apple USB Ethernet, not CDC-ECM/RNDIS and not an IP layer inside usbmux. Linux's ipheth driver expects vendor interface `ff/fd/01`, bulk Ethernet traffic with its legacy receive framing, MAC/carrier control requests, and pairing before use. Preserve the stock function's wire behavior through IOUSBDeviceFamily first. [Linux v6.12 ipheth driver](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/net/usb/ipheth.c).

Local evidence is `R/System/Library/SystemConfiguration/{USBDeviceConfiguration,USBEthernetSharing}.bundle`: configuration function addition, `AppleUSBEthernetDevice`/`IOEthernetInterface` lookup, and MobileInternetSharing/DHCP policy are present. The latter requires IPConfiguration and PreferencesMonitor. This is a phone-sharing-uplink policy; it is not proof of reverse tethering from a laptop, carrier-independent enablement, or a working Ethernet interface on PinePhone.

First establish a local link with private addresses and stock or original configuration code. Then make the laptop a gateway using an explicitly isolated route, forwarding/NAT, and DNS; validate a controlled HTTP origin before broader internet. Ancient Safari/TLS compatibility is a separate concern from packet connectivity. If the stock userland cannot enable the function under permitted local configuration, use an original CDC-ECM function attached to the exact IONetworkingFamily interface. A userland tunnel over usbmux would additionally need a native virtual-network interface and routing; it is not automatically cheaper.

Apple's public IONetworkingFamily describes controller/interface/DLIL integration, mbuf ownership, gated control operations, output queues, medium/link state, and interface attachment. Those concepts help rank 2b, but the public current headers do not validate 7E18's ARM 1.8 structure sizes or virtual offsets. [Apple IONetworkController](https://raw.githubusercontent.com/apple-oss-distributions/IONetworkingFamily/main/IONetworkController.h), [Apple IOEthernetController](https://raw.githubusercontent.com/apple-oss-distributions/IONetworkingFamily/main/IOEthernetController.h).

## Wi-Fi: two replacements and a private ABI

| Exact 7E18 component | Confirmed boundary |
| --- | --- |
| `com.apple.iokit.IOSDIOFamily` `1.0.0` (source identity 24.7) | `IOSDIOController`, `IOSDIOCommand`, `IOSDIODevice`, `IOSDIOSlot`, `IOSDIOIoCardDevice`, DMA/memory helpers |
| `com.apple.driver.AppleS5L8900XSDIO` `1.0.0` | `AppleARMIODevice` named `sdio,s5l8900x`; replace controller handling for A64 MMC1 |
| `com.apple.driver.AppleMRVL868x` `1.1.0` (source identity 104.15) | Provider `IOSDIOIoCardDevice`, manufacturer `0x02df`, product `0x9103`, network root `airport` |
| `com.apple.iokit.IO80211Family` `211.1` | `IO80211Controller`, `IO80211Interface`, `IO80211LegacyUserClient`, scanners/scan manager/workloop, PMKSA cache support |
| `com.apple.iokit.IONetworkingFamily` `1.8` | BSD Ethernet/interface transport underneath IO80211 |
| Stock userland | configd WiFiManager bundle, MobileWiFi framework, EAPOLController/eapolclient, IPConfiguration, captive-network policy |

`IOSDIOController`'s metaclass at `0xc0516e70` records an IOService-derived object of size `0x90`. `IO80211Controller` constructors at `0xc04b2e9c`/`0xc04b2f24` record size `0x2a4`, deriving from the IOEthernetController metaclass at `0xc04b00d0` (its constructor `0xc04a23a0` names IOEthernetController, size `0xa4`). These are exact local ABI anchors, not a complete wireless driver header.

The PinePhone chip is RTL8723CS on four-bit MMC1 function 1; Linux identifies Realtek `0x024c:0xb703` and routes it to the **8703B** chip description. It is not RTL8723BS. The reference requires `rtw88/rtw8703b_fw.bin`, initialization/calibration and transmit/receive processing. Its SDIO transport depends on Linux mac80211, so importing only the SDIO file does not provide association, scan, key handling, or the native IO80211 contract. [PINE64 component documentation](https://pine64.org/documentation/PinePhone/Further_information/Components/), [SDIO identifiers](https://raw.githubusercontent.com/torvalds/linux/master/include/linux/mmc/sdio_ids.h), [RTL8723CS binding](https://raw.githubusercontent.com/torvalds/linux/master/drivers/net/wireless/realtek/rtw88/rtw8723cs.c), [8703B chip/firmware definition](https://raw.githubusercontent.com/torvalds/linux/master/drivers/net/wireless/realtek/rtw88/rtw8703b.c), [rtw88 SDIO transport](https://raw.githubusercontent.com/torvalds/linux/master/drivers/net/wireless/realtek/rtw88/sdio.c).

Stock AppleMRVL868x contains its own Marvell firmware/bootstrap, command/event and scan/association expectations. That differs from Realtek register/FIFO/firmware formats; rebinding the stock Marvell provider to an A64 card or spoofing its SDIO ID will not make RTL8723CS operate. The Linux 88W8686 driver independently documents that chip's helper/main firmware and command/event framing. [Marvell SDIO reference](https://raw.githubusercontent.com/torvalds/linux/master/drivers/net/wireless/marvell/libertas/if_sdio.c).

`R/usr/libexec/wifiFirmwareLoader` identifies AppleBCMWLAN and 4325/4329 payloads. Its launch daemon is not evidence of a generic firmware loader for the original Marvell or new Realtek chip. Provide a separate lawful Realtek firmware path; do not redistribute extracted Apple firmware.

The implementation would require:

1. A64 MMC1 clock/reset/pinmux, card enumeration, CMD52/53, block/byte mode, in-band SDIO interrupts, bounded transfer/DMA ownership, and power control beneath IOSDIOFamily or a documented native card adapter. MMC1 is `0x01c10000`, separate from eMMC MMC2. Reusing existing storage primitives may help; it does not establish SDIO interrupt/command support. [A64 SoC tree](https://raw.githubusercontent.com/torvalds/linux/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi).
2. Realtek firmware readiness, EFUSE/calibration, RF setup, TX/RX descriptors and queues, firmware commands/events, interrupt flow, and MAC/MLME responsibilities currently supplied by rtw88/mac80211. Investigate each file's license before reusing code; the cited Realtek files offer GPL/BSD choices, while MUSB and other Linux components have their own licenses.
3. Exact 7E18 IO80211 controller operations and private request/event structures: capability reporting, scan request/result lifetime, association state and notifications, channel/country/RSSI, MAC address, enable/disable, packet delivery/output, authentication/key installation, and PMKSA. Locate getter/setter dispatch and caller layouts in this build's IO80211Family, MobileWiFi, and WiFiManager; later macOS headers are insufficient.
4. Native userland coordination so Settings scan/join, EAPOL/key exchange, DHCP, disconnect/reconnect, and reboot persistence operate honestly. Determine whether the firmware, driver, or stock EAPOL path owns each WPA2 step. A firmware-ready bit or a published interface is not association proof.

Board power remains an explicit early unknown: the v1.2b schematic labels Wi-Fi IO/DLDO4 as 3.3 V and battery-fed radio supply, whereas the current Linux board tree sets the IO regulator to 1.8 V. Resolve the actual board revision, known-good runtime rail state, and module requirements before writing PMIC settings. The board tree's PL4 control is Bluetooth enable, not sufficient evidence for Wi-Fi enable; the schematic shows distinct WL-PMU-EN and Wi-Fi wake signals. [PINE64 v1.2b schematic, sheets 5/6/14](https://files.pine64.org/doc/PinePhone/PinePhone%20v1.2b%20Released%20Schematic.pdf), [PinePhone board tree](https://raw.githubusercontent.com/torvalds/linux/master/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi).

## First acceptance tests after camera is complete

### USB

1. Before hardware, validate exact kernel selection, vtables, request ownership, EP0 phase model, short/ZLP handling, timeout/abort/reset callbacks, and finite FIFO/endpoint assignments. Unknown build or unsupported configuration must reject cleanly.
2. On the isolated 3.1.3 profile, capture real USB traffic for device/configuration/string descriptors, SET_ADDRESS/status completion, SET_CONFIGURATION, and reset/disconnect. Confirm full/high speed and actual bulk packet sizes. Repeat ten reset/replug cycles without leaked requests or stale endpoints. Preserve recovery to Jumpdrive and do not expose a block-storage function in XNU.
3. Laptop usbmuxd must negotiate with the stock device mux; `ideviceinfo` must obtain ProductVersion 3.1.3 through lockdownd. Use ordinary isolated host pairing state and synthetic research identifiers. Then sustain `idevicesyslog` while AFC copies a saved camera photo from `/var/mobile/Media/DCIM`; compare byte hashes and decode the returned photo, including after a phone reboot.
4. Test stalled endpoints, concurrent AFC/log traffic, disconnect mid-transfer, and recovery. Capture real error/completion counters. Measure CPU load and camera preview while bulk PIO runs. Test idevicescreenshot separately only after its authentic service is present.

### USB networking

1. Capture the native Ethernet configuration, host ipheth or chosen CDC binding, real phone IOEthernetInterface, MAC address, and link status. Start with private static IPv4 and bidirectional ping/HTTP to the laptop; no carrier/Apple server is needed.
2. Run AFC and local network traffic concurrently, then replug and reboot. Only after that add the laptop gateway and confirm route, DNS, and a controlled remote HTTP response. This accepts internet packet transport; legacy browser/TLS coverage is reported separately.

### Wi-Fi

1. Confirm board revision/rails/enable state; enumerate MMC1 via CMD5 and read CCCR/FBR/CIS. The real card must identify as Realtek, not fabricated Marvell. Prove MMC2/eMMC and protected M68/N45 regions are unaffected.
2. Upload only the correct lawful Realtek firmware, observe real readiness/interrupts, and validate transfer lifetime and recovery before transmitting. Retain actual calibration data and truthful 2.4 GHz capability reporting.
3. Scan an owned test AP with changing real observations; join WPA2 with a correct key and demonstrate rejection of a wrong key. Confirm authentication/key use from both driver evidence and AP traffic/state, then DHCP and bidirectional packets. No fake scan results, connected state, or capabilities.
4. Verify Settings, disconnect/reconnect, reboot persistence, and concurrent camera operation. Power management, Bluetooth coexistence, roaming, and additional security modes follow basic stable networking.

All later hardware tests retain the normal stage → boot → capture → recover flow, isolated 3.1.3 storage/rollback and protected-region verification. Automount pauses apply only to active hardware runs and must be resumed on pause/finish. This research did not alter automount state.

## Local source checksums and limits

These hashes identify inspected stock files; the first two were independently rechecked while completing the draft. Other hashes were computed during the same research pass. They do not authorize a changed image for hardware staging.

| File relative to R | SHA-256 |
| --- | --- |
| `System/Library/AppleUSBDevice/USBDeviceConfiguration.plist` | `518598c4bd52296e4a7d3c8d2ae738143c615481ab9daab920459c43b538e153` |
| `System/Library/Lockdown/Services.plist` | `872636899070bc99dd9f65f01a2ba0c42d6b58879da31d75d5929065ee5484f0` |
| `System/Library/LaunchDaemons/com.apple.mobile.lockdown.plist` | `07fc03b7614da76e15211eb0eaab1ba3259d50700361e7e60be2afe41d105d5e` |
| `System/Library/LaunchDaemons/com.apple.wifiFirmwareLoader.plist` | `97b23fc726576f5415d9500bd068cc9af03443962cb38c6f77c9e6f33088fe68` |
| `System/Library/SystemConfiguration/USBDeviceConfiguration.bundle/Info.plist` | `aa14dc1b628afa98e792be6c6fc89d51a327f30202ab98ea9aeb25c603de48a2` |
| `System/Library/SystemConfiguration/USBEthernetSharing.bundle/Info.plist` | `3f9926093601b4554a96f2ab25ca287e231d0b0d5132e1f8cd815477ddad982c` |
| `System/Library/SystemConfiguration/WiFiManager.bundle/Info.plist` | `8e455bb78cca70e770dfb93c2470391375fb4ad3a12c029165150092ed816547` |

Linux v6.12 citations are versioned. Linux/Apple/libimobiledevice `master`/`main` citations record the primary sources observed on 2026-10-03 and can change; pin their commits before a code port. This draft contains no runtime proof of USB enumeration, service compatibility, Wi-Fi association, or internet access on the PinePhone. The incomplete private ABI and stock tethering policy are the principal schedule risks.
