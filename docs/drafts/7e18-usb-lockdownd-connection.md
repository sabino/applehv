# 7E18 stock mux and local lockdownd connection

AHV-036, 7 October 2026. The isolated-underrun correction passes physical
enumeration until the finite trial cutoff. The host daemon explicitly
confirms a stock v2.0 mux handshake with the exact synthetic identity.
Its subsequent non-SSL port62078 connection fails with LOCKDOWN_E_MUX_ERROR
before QueryType or pairing. Preflight hides the device from client lists.
This is a local connection gate; activation, TLS or pairing failure is not
established. The underlying SYN/reply/transport cause remains unproven.

The stock guest reports three reads and three writes without I/O errors.
The PIO timer completes15,023 polls/error0 and retains no first error. Full
protected recovery passes12 intervals/719 files, clean filesystems and
unchanged protected regions/photos. Cleanup returns BUSY(-2); automatic
watchdog/RTC recovery succeeds without claiming clean controller teardown.

The next diagnostic retains the first eight successful1–64-byte bulk FIFO
operations in a792-byte supplemental capture. It records exact bytes,
direction, endpoint, generations and the existing operation timestamp/sequence.
It adds no bus, FIFO, counter or stock callback operation. FIFO write proves
publication, not wire ACK. Zero/short-copy operations are excluded; attempted
and overflow count eligible operations. Bus reset retains the first records;
new PIO initialization clears them. The existing command gate freezes the
capture, and bounded hex serialization occurs after cleanup.

The ordinary-user host reader is extended only for the synthetic native
Mux endpoints02/83. A contemporaneous exact port/VID/PID/serial guard admits
each submission; paired completion data requires the same observed identity.
Unknown payloads are withheld. HCD URB data and sampled sysfs identity do not
prove wire-stage ACK or exclude an unsampled reconnect. Original captures and
the original reader remain intact. No privilege or service-policy change is
needed for this step.

The isolated profile preserves the early watchdog, finite lease, RTC recovery,
RAM-only writes and full protected readback. The old20-byte-only candidate
was never staged: the daemon journal already closed its version-handshake
gate. The new capture includes the next connection packets instead.

The new reader passes30 original synthetic fixtures and independent review.
Its actual ordinary-user admission passes before any hardware path, including
exact bulk guards, zero initial drops and owned-child EOF/reap. Candidate2 is
staged with older profiles unchanged and read-only exports restored. The next
boot retains the diagnostic identity: the observed constructor failure
precedes identity queries, so changing labels or UDID cannot explain it.
No host daemon policy or device identity has changed.

Packet2 now localizes the first connection failure. Six logical frames decode
identically from host HCD observations and the eight device FIFO snapshots.
The host SYN reaches62078; stock Mux reports BSD errno61 (ECONNREFUSED), then
the laptop receives its real RST. This precedes identity, TLS and pairing.
The PIO timer completes14,843 polls/error0. Listener-startup delay remains a
hypothesis; an isolated delayed-start trial will test it without Apple text,
identity or host service-policy changes.

Full recovery passes12 protected intervals and737 boot files, clean7E18 HFS
volumes/fsck0 and FAT/fsck0, with automount resumed. The original runner report
remains failed: its packet parser missed leading UART CR bytes, and usbmon
whole-capture completeness is false (unknown/recovery traffic, three missing
completion identities at cutoff and one queued record at close; no drops).
Boundary-only CR parsing now passes43 fixtures and validates the unchanged
eight-record section. These limits do not erase the six matched fault frames.
[Physical evidence](../../validation/pinephone-usb-lockdownd-capture-2026-10-07.json),
[Darwin errno definition](https://raw.githubusercontent.com/apple-oss-distributions/xnu/xnu-1456.1.26/bsd/sys/errno.h).

The delayed-start diagnostic is built separately. Its original wrapper stores
RUN arguments and waits30 measured seconds without acquiring hardware or
publishing the family. The existing serialized parent poll starts the complete
unchanged transport once; active80s cutoff begins then. Cleanup can cancel
before start and returns BUSY during admission/start. Wrong frequency, counter
rollback or an80s waiting deadline fail closed. The default/zero option retains
all six baseline ARM objects byte-identically. Production profiles are unchanged.

The separate trial uses a finite180s pet lease so the later USB attempt fits
before recovery; early16s WDOG/RTC/RAM-only protections remain. The actual C
lease fixture covers its24MHz deadline above2^32 ticks. Full checks pass65
CTests/766 Python tests, plus62 focused sanitizer scenarios and43 parent
fixtures. Kernel bytes match the preceding trace profile, and the USB slot has
13,512 bytes free. [Candidate evidence](../../validation/pinephone-usb-start-delay-2026-10-07.json).

## Delayed trial and next kernel observation

The30-second full-START deferral executed (30.015488s) before native
enumeration at81.772s. It still yields the same six matched Mux frames ending
in stock error61 for62078 and RST. This rules out the tested additional delay
as a remedy; it does not establish lockdownd's runtime state. Pairing was not
attempted. Automatic Jumpdrive recovery at214.101s and the complete readback
pass12 protected intervals/755 files; automount resumes. Cleanup−2 and global
usbmon incompleteness remain reported.

The owner requests a kernel snapshot at the real SYN: referenced lockdownd
PID/version, prospective restart/exit history including earlier PID18, its
listening FD sockets and addresses, and lo0 flags/127.0.0.1. Original boot-time
observers may wrap the existing guarded activation hooks and the two stock
exit-preparation callsites without changing their behavior. Old unobserved
exit history cannot be recovered from a current process lookup. Capture the
state at the exact stock Mux BSD-connect boundary and defer UART formatting
until the finite trial's trace dump. No Apple userland text changes.

## Guarded prospective snapshot implementation

The original diagnostic module wraps the sole stock Mux `sock_connect`
literal at0xc04ee48c and forwards the real call exactly once. At the first
62078 connect it records a measured begin/end interval, references PID1..256
and each matching lockdownd's FD0..255, and retains copied socket type, true
listening flag and bound address. Higher PID/FD bounds are explicitly
unexamined. The exact7E18 getsockopt omits SO_ACCEPTCONN; the observer reads
the actual16-bit so_options(+6) under the stock socket lock while holding its
fileproc reference. It uses referenced lo0 flags and a stock allocated AF_INET
address list, freeing the complete list before releasing the interface.

Boot-loaded wrappers preserve the accepted activation payload and observe
successful exec/image completion, exact scoped hw.machine queries and the
two normal/fallback exit-preparation calls. A copied PID/version identifies
an observed incarnation; queries alone never count as restarts. Normal exit
records retain the raw committed wait status; fallback zero has no inferred
cause. SYN-time copied summaries remain separate from the later dump summary.
All observation is RAM-only and UART formatting occurs with the frozen trial
trace. No Apple userland code, socket/interface state or authentication changes.

The actual kernel is XNU1357.5.30. Address/argument/lock evidence comes from
its preserved exact-build binary, not an assumed adjacent public kernel ABI.
The22,176-byte closed module fits already reserved spare RAM at0xc0890000,
with43,360 bytes free. Initial/bootstrap mapping inspection supports the same
existing executable supersection as USB; the phone's current mapping remains
a runtime acceptance gate. The isolated profile keeps early16-second WDOG0,
finite180-second pet lease, RTC T/F and volatile writes. Full65 CTests/770
Python tests,25 sanitizer scenarios, ARM/Thumb forwarding/register checks
and staging dry-run/publish/restore pass. The physical observer now executes;
its live mapping descriptors were not read.
[Build record](../../validation/pinephone-usb-kernel-snapshot-2026-10-07.json).

## Physical SYN snapshot

The complete saved snapshot covers the stock Mux request to
`127.0.0.1:62078`. Its referenced census and original connect span 0.242875ms
at nominal24MHz. PID18/version18 is `lockdownd`, present and not exiting.
Its scanned FD0..255 contain only fd3 AF_UNIX/datagram and fd26
AF_UNIX/stream, neither listening. All reported socket queries and reference
releases succeed. There is no observed AF_INET/TCP62078 listener in that
daemon's scanned descriptors; higher FDs/PIDs and other processes remain
outside this bounded observation. lo0 is UP (`0x8049`) and has127.0.0.1.

Both connect-edge lifecycle summaries have two retained events: successful
image completion for PID/version18/18, then its scoped hw.machine query.
One successful incarnation and zero observed restarts are recorded, with no
overflow/contention or exit-preparation row before this SYN. The scoped-query
caller remains alive at the snapshot. Earlier unobserved trials' exit status
cannot be recovered. The later dump retains four events but prints only the
earlier two; the later event kinds/statuses remain unknown.

The raw stock connect result36 is distinct from the later stock Mux refusal61
and RST. Host usbmon captures six complete handshake/SYN/refusal frames, but
the device packet section never arrives: no host/device byte or absolute-time
match is claimed for this run. The requested kernel state is captured; why
lockdownd has no observed TCP listener is still unproved.

Exact-binary read-only inspection finds that the remote worker calls the
IPv4 socket constructor after initialization, including the scoped iFPGA
activation path. A scoped query can also originate in a separate notification
callback, so that query alone does not prove the remote worker's progress.
The next minimal diagnostic observes real lockdownd socket/bind/listen and
related syscall entry/results, with current-thread identity and bounded loss
reporting. It must preserve every stock call, error and userland text byte.
The private evidence is
`work/usb-mux-handshake-20261007-001/kernel-listener-init-research/receipt.json`.

The original trial remains failed: the230.059s capture deadline interrupts the
EP0 dump, serial release is not acknowledged, and automatic recovery is not
observed. Root subsequently verifies UART ownership is released and stops
new trials. The owner returns the phone to Jumpdrive; mandatory read-only
recovery passes12 protected intervals/774 staged files, 7E18 HFS checks and
FAT fsck0, with automount resumed. Another unattended boot requires repair and verification
of that recovery path. The configured watchdog is not evidence that it reset.
