# 7E18 lockdownd: listener prerequisites and stable identity

7 October 2026. AHV-036. Static inspection through the Ghidra MCP server at
`127.0.0.1:8093`, project `codex`, before another phone trial. Addresses below
are original executable/cache virtual addresses, not live program counters.
No Apple text, signature policy, FairPlay check or external service changed.

## Why a live process can have no port 62078

`main` (`0x862c`) completes the main initializer (`0xab08`) before creating
the local, remote and miscellaneous workers. The remote worker (`0x1471c`)
calls its initializer (`0x9974`, call at `0x14738`), then calls
`create_inet_sock` (`0x78c4`, call at `0x14744`). The constructor binds IPv4
ANY:62078 and listens with backlog 128. Errors close the descriptor and end
this worker; this path has no constructor retry loop.

| Pre-listener step | What the inspected implementation establishes |
| --- | --- |
| Main initialization | Loads local data/preferences; repairs local directories; retrieves platform/baseband/MAC properties; determines device class; initializes locale/checkpoint state; synthesizes identity and reads local activation state. These precede worker creation. |
| Registry identity lookup | Matching-service calls for `baseband`, `sdio` and `bluetooth` have no explicit wait loop here. Missing properties log an error and continue. A missing radio MAC is not evidence of a radio-probe timeout. |
| Remote initialization | Applies local SystemConfiguration state, reads OS/chosen properties, loads or creates private keypairs, loads Services.plist, queries baseband/SIM information, migrates local activation state and checks activation, then scans local developer-agent files. |
| Keypairs | Missing local PEM files lead to ordinary 1024-bit RSA generation through Security. CPU/entropy/IPC work can take time; no explicit deadline is imposed by this initializer. The inspected private baseline already has both device PEM files; their contents remain private. This does not establish the presence of the separate activation keypair. |
| SIM/baseband | `lookup_baseband_info` (`0x6d98`) requests SIM status, phone number, ICCID, IMSI, firmware and bootloader version through CoreTelephony. Returned errors generally log and continue; an RPC that has not returned still blocks this initializer. |
| Activation | `0x9528` checks local state, including the FPGA branch. This occurs before the remote worker creates its listener. No network activation is part of our changes. |
| CheckinTimeout | This is a later StartService protocol error in request dispatcher `0x10e40`: a service check-in `select` has a five-second wait. It is not the listener's startup timeout. |

The inspected CoreTelephony image confirms local bootstrap lookup of
`com.apple.commcenter`, connection registration and synchronous Mach RPCs.
`__CTServerConnectionCreateWithIdentifier` (`0x30a1eedc`) performs a client
check-in; SIM status (`0x30a12c4c`) and ICCID/IMSI/version routines use the same
send/receive pattern. Their `mach_msg` options are 3, timeout argument zero,
without a receive-timeout option. A value of 300 in some calls is the receive
buffer size, **not a 300-second timeout**. Several calls hold a connection or
telephony-center mutex. `_CTSettingCopyMyPhoneNumber` can retry after
re-establishing its connection.

This identifies a possible blocking path, not the phone's current blocking
instruction. The earlier phone snapshot establishes a live lockdownd with no
observed listener, healthy lo0 and no observed exit before the SYN. Its own
log and timed thread/socket evidence are still needed to distinguish the
pre-worker initializer, keypair work, CommCenter RPC and a constructor error.
CoreTelephony's error default of SIM-ready is not a truthful no-SIM result;
we will not turn an IPC failure into synthetic SIM/carrier success.

**CommCenter added to the same diagnostic.** Its actual entry (`0x270c`)
selects main (`0x86bc`), which calls initializer `0xc8ca`. This checks
`/dev/mux.spi-baseband` and `/dev/mux.h5-baseband`. The early hw.model and
hw.machine calls are conditional on finding a baseband device: they cannot
guarantee a main-thread capture on our missing-baseband board. The initializer
creates an internal worker (`0xcc50`) before checking in its launchd service
through `0x1a99c`, call `0x1a9be`, Thumb return `0x1a9c3`.

Observe the genuine bootstrap check-in for `com.apple.commcenter`, not just
its later lookup. The inspected MIG request is ID 402 with a 128-byte service
name field at offset 32, send size 168 and receive limit 48. A successful
reply is ID 502, complex, 40 bytes with one port descriptor; it has **no
RetCode field**. The error reply is 36 bytes with RetCode at offset 32.
The kernel trap can use a continuation for a blocked receive, so a C trap
wrapper's return alone cannot establish reply completion. The candidate
observes the ordinary successful copyout as well, with thread/process/version,
user-buffer and message correlation, preserving the original calls/results.
Only this unique startup request supplies the owned CommCenter main-thread
reference. Periodic samples include CommCenter's PID/socket/main-thread state
and observed check-in status; an unobserved request/reply remains unknown.
Check-in success does not itself establish that its run loop can answer RPCs.

## The two hw.machine queries have different purposes

| Call / return address | Effect |
| --- | --- |
| `0xb444` / `0xb448`, main initializer | Sets ProductType and device-class/name/family/checkpoint choices. Returning iFPGA here changes more than activation. This caller must receive stock iPhone1,1. |
| `0x95f4` / `0x95f8`, activation checker | Recognizes iFPGA and takes the local activation branch: Activated/iTunesHasConnected state, non-bricked state and its notification. The activation callback at `0x13fa0` reaches this same checker. |

The candidate replaces the previous process-only answer with an exact-build,
exact-process **and activation-caller** guard. It validates the current owned
syscall context and two bounded user-frame reads before selecting the already
authorized activation helper. Every other case calls the stock hw.machine
handler. Global hw.machine/hw.model, HardwareModel and Apple executables remain
unchanged. The main initializer's ProductType returns to stock iPhone1,1,
and every other process receives the stock answer. Failed context/frame reads fall back to stock.
The guard's positive and negative ARM/Thumb cases pass offline; it has not yet
been exercised on the phone.

## Exact UDID inputs and missing-value behavior

The main initializer appends valid CFStrings, without added delimiters, in
this order. It converts the ASCII inputs to UTF-8 and publishes lowercase
hex SHA-1 as UniqueDeviceID. The separate inverse identifier reverses input
order and is not the USB identifier.

| Input | Stock source |
| --- | --- |
| SerialNumber | IOPlatformExpertDevice's IOPlatformSerialNumber. Actual AppleARMPE turns the root DT serial-number's NUL-terminated bytes directly into OSString. Its inherited legacy IODT serial rearrangement is not used. |
| InternationalMobileEquipmentIdentity | Service name baseband, property device-imei. We provide no baseband or IMEI identity. |
| WiFiAddress | Service name sdio, six-byte local-mac-address; formatted lowercase colon-separated hex. |
| BluetoothAddress | Service name bluetooth, same property and formatting. |

`UniqueDeviceID = hex(SHA1(serial || IMEI || WiFi MAC || Bluetooth MAC))`.
Missing/non-string values contribute no bytes. The chosen unique-chip-id/ECID
is loaded later and is **not** an input to this build's UDID. Missing MACs do
not generate randomness. The “faked Wi-Fi” branch substitutes the fixed
`00:00:00:00:00:00` only for iPod1,1 when that branch has a Wi-Fi value; it
does not supply the iPhone1,1 fallback.

No PinePhone radio MAC was established from the current recovered inputs.
The next isolated candidate therefore uses fixed locally administered
synthetic values, as the owner authorized:

- SerialNumber: `SYN00001AHV-PINE0001`.
- Wi-Fi identity property: `02:50:49:4e:45:01`.
- Bluetooth identity property: `02:50:49:4e:45:02`.
- No IMEI input; predicted UDID and USB serial: `eb258025e5eabddb4c43488dfe899b14eb3842de`.

The private baseline data_ark contains none of the identity keys above, so it
does not contribute a retained IMEI/MAC/UDID in this inspected input. Actual
GetValue output remains the acceptance gate for the predicted digest.

Identity-only root DT children can publish the two MAC properties through
stock generic platform nubs before userland. They have no reg, compatible,
platform function or working radio driver. The real SDIO driver does not
match this generic nub. Stock Bluetooth BTReset can match the name but its
missing reset/wake function check returns before hardware access. The build
guards this actual prelinked catalog and behavior, preserves unrelated DT
bytes, and rejects conflicting existing identities. USB serialNumber is set
to the predicted digest; VID/PID and interface layout remain unchanged.

## One confirming trial, followed by stability acceptance

Use a new RAM-COW sibling of the accepted 3.1.3 profile, with the caller guard,
identity-only DT properties and matching USB description. Continuous UART and
ordinary-user usbmon must start before boot. Sample bounded referenced
lockdownd socket state and guest calendar/counter anchors every five seconds
for approximately two minutes; retain main-thread state only through a proved
safe exact-build ABI, with explicit unavailable/error status rather than
unsafe pointer reads. Capture the stock /private/var/logs/lockdownd.log before
unmount, with a 4 KiB prefix and 4 KiB tail and explicit omitted bytes/errors.
The stock LogToDisk default is enabled; no preference/text change is needed.

Before sleepable log reads or UART dumping, stop further watchdog pets and
rearm the approved WDOG0 with an independent 16-second expiry. Cap the EP0
dump to 32 head and 16 newest-tail events, preserve the first-error and packet
summaries, and emit truncation counts. Extend this diagnostic's finite pet
lease to 300 seconds and parent recovery observation to 400 seconds. These
limits do not imply VFS or UART cannot block; independent reset is essential.
Keep production watchdogs off. RTC T/F recovery and protected-region readback
remain mandatory.

The sampler identifies lockdownd's main thread from its proven main-initializer
query and CommCenter's main from its proven service check-in. It owns thread,
task and map references, briefly suspends the target to obtain its stock
17-word user register state and reads bounded r7 frame candidates through
the target map. Every successful suspension has a resume path. These are
saved user PCs and heuristic frame candidates, not current kernel PCs or a
guaranteed complete backtrace. Both processes' main threads are sampled;
lockdownd's separate remote worker is localized by its own stock log first.

Try unpaired stock identity queries only after a real 62078 listener appears.
If the log localizes a missing-baseband/SIM wait, inspect the corresponding
CommCenter path and implement a truthful unavailable/no-SIM response without
fake carrier, modem identity, Apple traffic or altered signed text. This is
conditional follow-up, not a pre-emptive activation or pairing override.
Verify actual USB serial equals stock UniqueDeviceID on this boot and one
subsequent automatically recovered boot before accepting identity stability.
Normal pairing, ideviceinfo, syslog and AFC remain separate acceptance gates.

## Reproducible inspection inputs

| Artifact | SHA-256 |
| --- | --- |
| Original extracted 7E18 lockdownd | `8c0688628bc73cc9fa08986779cdf7107cfe011d0a15c21b2a9fcabc3e18f0be` |
| Original independent 7E18 kernel Mach-O | `f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9` |
| Original-VA CoreTelephony extraction inspected in Ghidra | `667e83b72aa266f9317c4d652f893b135bb6fbf6be844448c38be7e3a6321a6b` |
| Original extracted 7E18 CommCenter | `5e4aaa49c9ca2e05b3c0f58a462311097172ab2503505340e442c29ff7fdf3e3` |
| Inspected baseline lockdownd log | `b98e19775d64ef201ca8ef706dd5385b9d7482bd436ebbafc3a20e86bea32e8b` |

Ghidra binaries are `/lockdownd.7E18-e599f8`,
`/kernel.independent.macho-f13200` and
`/CoreTelephony.cache2.macho-67cffc`, plus `/CommCenter-f2c11d`. Private decompilation, import/extraction
recipes, cross-references and instruction evidence stay in ignored
`work/usb-mux-handshake-20261007-001/lockdown-static-root1/` and the adjacent
kernel-query/identity/log/recovery research folders. This document contains
original findings and addresses, not Apple source or extracted executable
content. No confirming phone trial has run with these changes yet.

## Physical follow-up: completed combined diagnostic

The captured 7 October trial keeps lockdownd PID/version18/18 alive and first
observes its TCP62078 listener at sample18 (FD8, ANY address), continuing
through sample25. CommCenter PID/version30/30 completes a correlated genuine
launchd check-in. Its available main-thread samples are in CFRunLoop.
Lockdownd sample11 is ICU locale-resource work; sample12 is CESM context
initialization IPC; samples13–25 are its normal notification runloop. The
main-thread wait is therefore not the later remote activation-key generation.

Current-date own-log entries place startup at18:38:33, activation-key creation
at18:38:58, and activation at18:39:10. First sampled listener presence is
18:39:14.236998. Five-second sampling and whole-second log timestamps do not
establish exact bind time or isolated RSA duration. Older1970 log lines are
retained donor history, not current MAC-lookup failures. Pairing PEMs and the
activation keychain identity have different reuse conditions; preserving the
former alone cannot eliminate the observed activation-key creation.

The inspected absent-baseband branch skips hardware initialization and still
publishes CommCenter. Its stock SIMStatus fallback maps to Ready even without
hardware and also survives some client errors, so a Ready string cannot prove
a SIM or served RPC. No dummy modem node or invented SIM/IMEI is justified.

The next change is USB admission after the real listener observation, with a
180-second fallback. Startup optimization remains secondary. The bounded dump
and independent watchdog recover automatically; all protected readbacks pass.
The original runner retains its strict whole-usbmon completeness failure.
[Physical receipt](../../validation/pinephone-lockdownd-combined-physical-2026-10-07.json)
pins the original capture, private instruction maps and recovery report.
