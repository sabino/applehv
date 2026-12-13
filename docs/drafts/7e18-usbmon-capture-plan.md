# 7E18 host enumeration capture plan

This is a read-only planning draft for AHV-036. Root owns actual privilege,
UART, staging and the phone. No capture or hardware operation was performed
for this draft. The owner has reopened USB as the top priority; the previous
three-attempt parking rule is not a reason to stop this focused series.

## Capture before the device connects

Root has reported that `pkexec /usr/bin/modprobe usbmon` succeeded and that
`/dev/usbmon1` exists with mode 0600. If the owner uses a terminal instead,
the exact module command is `sudo modprobe usbmon`. Keep usbmon permissions
unchanged. Agent privilege follows the [Omarchy skill's privilege
rule]: use `pkexec` for the bounded
reader because the agent cannot answer a terminal password prompt.

Read-only PATH inspection found `python3`, but no `dumpcap`, `tshark`,
`tcpdump` or `usbmon` executable. No package installation is required for
this first descriptor experiment. A small original Python reader can use
the documented binary usbmon API behind one reviewed, time-limited command:

```sh
pkexec /usr/bin/timeout --signal=TERM --kill-after=3s 180s \
  /usr/bin/python3 /absolute/path/to/reviewed-reader.py \
  --bus 1 --target-port 1-2 --duration 175
```

This is the exact execution shape, not a command to run before that reader
exists and root has inspected it. The reader opens `/dev/usbmon1` only,
uses nonblocking reads/ioctls with a finite deadline, retains at most 64
data bytes per control event, and sends filtered records to stdout. The
ordinary user process writes its new ignored `work/` capture directory.
No elevated output-file creation, udev edit, broad `/dev/usbmon0` capture,
privileged shell or USB-device transaction is needed. Root stops the reader
after native failure/enumeration and automatic recovery.

For a simpler first capture, the debugfs text `1u` endpoint can expose the
entire 18-byte descriptor. It must be verified to exist before choosing it;
the successful module load alone does not establish a mounted debugfs.
Upstream text capture keeps only the first 32 payload bytes and has bounded
event queues. Its timestamp is monotonic microseconds with a 4096-second
wrap. This is sufficient for the initial descriptor, but not arbitrary AFC
or configuration data. [Linux text implementation, read only](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/mon/mon_text.c).

The binary ABI supplies a 64-byte header with URB ID, event type, bus/device/
endpoint, direction, setup flag, status, transfer length, captured length,
setup bytes and realtime seconds/microseconds. `MON_IOCX_GETX` preserves all
header fields; a 64-byte data allocation is enough here. Query
`MON_IOCG_STATS` at start/end and sum every dropped count; it resets on each
query. Drain queued events before closure. A drop, truncated payload,
application limit or unpaired URB invalidates a claim that the first fault
was completely captured. [Documented API](https://docs.kernel.org/usb/usbmon.html),
[Linux binary implementation, read only](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/mon/mon_bin.c).

## Filter attempts, not a successful device identity

The current known physical topology is bus 1, port `1-2`; its Jumpdrive
address was 108 when root delegated this study. Addresses 1, 3 and 5 belong
to the root hub, Bluetooth and webcam. Recheck that topology before capture;
these numbers are a snapshot, not permanent filters. Usbmon records bus and
address, not port. A failed native attempt can use address 0 or a temporary
new address without ever publishing a persistent sysfs device or VID/PID.
Filtering on `05ac:1290` or only address 108 would lose the decisive transfer.

In memory, admit bus-1 EP0 control candidates at address 0 and addresses not
owned by existing unrelated devices; keep the current phone's control URBs
as a positive reader check if desired. Discard bulk, interrupt and ISO payloads
immediately. Attribute candidates to target-port kernel attach/reset intervals
and their attempted device numbers before writing raw records. Save only
target-attributed control data and `usb 1-2:` kernel lines. Observe other attach
notifications only for ambiguity detection. If another bus-1 device enumerates
concurrently, leave ambiguous address-0 records in memory and report the
attribution gap; do not store another device's payload. Do not disconnect or
disable unrelated laptop devices to simplify capture.

## What to retain and compare

For every descriptor attempt, pair `S` with `C`/`E` by URB ID and submission
generation, since IDs can be reused. Retain all five setup fields, submitted
length, completion errno, actual length, captured length/data flag and the
actual returned bytes. Group the first `80 06 0100 0000` request and every
repeat, regardless of requested length (8, 18 or 64); retain SET_ADDRESS,
configuration controls and their completions on the same target too.
Record incomplete pairs explicitly, never as a zero-byte completed transfer.

`-71` is EPROTO and is not a unique diagnosis of the data phase: controller
drivers can use it for protocol/bitstuff/no-response failures. A control URB
reports the whole transaction; a zero actual length does not identify a
SETUP, IN-data or OUT-status wire-stage ACK by itself. Even a nonzero payload
with a failing completion can mean data arrived before a later failure.
[Linux error meanings](https://docs.kernel.org/driver-api/usb/error-codes.html).
Host usbmon is an HCD request/completion observation, not a physical packet
analyzer; do not rename a completion or submission as a captured bus ACK.

Correlate the host setup submission with device SETUP bytes, then device
serviced-RX command/readback, FIFO bytes/length, TX-ready/DataEnd command and
fresh CSR0 readback, subsequent TX interrupt/ACK-exit, reset and first error.
The previous physical capture has 192 retained records of 201 attempts;
all retained results are zero and the decisive late events are missing.
Its source is `work/emmc-boot-20261006-001/usb-trace-run1/uart-live.raw`,
SHA-256 `844437ba77e5754278289a30bb2085235217b6fafb13afb1e613bc7cc1b961f3`.
The new device-side buffer must report zero overflow through the first
failure, not merely print a longer initial prefix.

For each transaction, the useful comparison table is:

| Host observation | Device observation | First-fault question |
| --- | --- | --- |
| Descriptor submission and requested length | Identical SETUP bytes and reset epoch | Did the same request reach EP0? |
| Completion time/status/actual data | ServicedRxPktRdy readback before FIFO and TX command | Was RX ownership actually retired before IN publication? |
| Returned 0/partial/all 18 bytes | FIFO writes, fresh TX-ready state and TX/ACK events | Did bytes leave the device, or only enter its FIFO? |
| Retry or disconnect, target kernel errno | First nonzero result, CSR/index/width and reset | Which earliest mismatch is observed on both sides? |

Do not move to interrupt dispatch only from an assumed 1 ms timer period.
Use measured host completion deadlines and device event gaps to determine
whether service latency overlaps the failed request. A documented register
ordering/width/index violation is a smaller first experiment than an IRQ
rewrite when that violation is directly observed.

## Timestamp and acceptance boundaries

Record `time.time_ns()` and `time.monotonic_ns()` together immediately before
the reboot command and at usbmon readiness/start/stop. Add the absolute monotonic
start anchor to the existing UART timeline; its historical `end`/`elapsed`
fields only locate each SSH chunk in the raw file. Record monotonic receipt
time for each new chunk without changing its bytes. For text usbmon, unwrap
the 4096-second clock around the recorded host monotonic anchor. For binary,
preserve original realtime timestamps and map through paired host anchors;
flag a wall-clock step rather than silently aligning across it.

Use the exact matched SETUP/event sequence to relate guest 24 MHz counter
ticks to host observations. UART chunk receipt has SSH, buffering and 115200
baud serialization delay; do not treat it as the hardware event timestamp
or claim sub-millisecond cross-host synchronization from it. Keep guest
relative intervals and host URB durations independent where alignment is
uncertain.

The focused experiment succeeds when the laptop enumerates the native phone,
or when an exact first violated invariant is pinned to the same transaction
by host outcome and a complete device trace. If usbmon only gives EPROTO/0
bytes and the device trace still lacks a discriminating readback, state that
smaller missing fact and add it before another protocol change. Retain hashes,
loss statistics, UART, filtered host capture and the protected recovery report.
