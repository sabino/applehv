# Original PinePhone USB peripheral foundation

AHV-036 targets A64 MUSB behind 7E18's stock IOUSBDeviceFamily and
AppleUSBDeviceMux. This directory contains original MIT code. Numeric ABI
metadata and hashes are selected by the immutable kernel hash in
`specs/guest/usb-bindings.json`; no Apple binary or implementation is included.

`transfers.c` models finite non-isochronous endpoint queues and descriptor
ownership. IN bytes become actual only after bus acknowledgement. OUT actual
counts reflect descriptor writes. Short packets, cancellation, timeout and
partial failures retain real progress. Abort unlinks the whole old queue
before callbacks, so callback resubmission creates a new queue. The original
PIO adapter must map these results to the stock request/completion ABI.

`lifecycle.c` owns an unpublished object, work loop and command gate. Allocation
and start failures unwind them. A failed event-source removal retains ownership
for an explicit retry. Two physical cycles also returned constructor/deletion counts 2/2, real
class counts 0/0 and no owned resources. Publication was disabled.

`native_probe.c` uses the exact base allocation, constructor, metaclass and
deleter with an original per-instance vtable. All hardware hooks reject use;
no Synopsys device, function client or registered replacement class is created.
It checks real metaclass counts, borrowed work-loop lifetime and repeated
construct/dispose cycles. The mutable metaclass object is checked by its live
vptr after normal kext loading; runtime CRCs cover immutable code and vtables.

`native_trial.c` is an explicit temporary hardware diagnostic. It combines the
USB probe with the standalone raw MPU diagnostic and read-only
`musb_observe.c` preflight, cleans up both, then returns to normal boot.
An earlier explicit early-boot reboot stalled and required owner reset. It has no timed
watchdog and does not change the accepted 3.1.3 profile. A cleanup failure stays
visible and blocks normal continuation. The build/link helpers never stage or access a device.

Publication, MUSB/PHY operation, enumeration and lockdownd pairing remain
acceptance gates. See the private-ABI evidence and register sources in
[`7e18-usb-controller-abi.md`](../../../docs/drafts/7e18-usb-controller-abi.md)
and [`7e18-usb-publication-abi.md`](../../../docs/drafts/7e18-usb-publication-abi.md).

The exact native publication adapter now provides all seventeen hardware suffix
hooks through an original finite FS-only controller. Ordinary stock-family
start/initialize publishes the controller and lets PTP and AppleUSBMux register.
The explicit disconnected trial observed stock Mux and later PTP registration,
but its first polling window expired before descriptor admission. Enumeration
and pairing remain unproven. Nonzero native request timeouts reject until the
scheduler contract is bound. Disconnect/cancel retains published stock children
and their workloop; whole-controller teardown is not claimed.

`native_publication_trial.c` is linked only into selected guarded COW trials.
Its periodic callback runs on the normal input thread after the initial complete
payload CRC checks. The default local poll window is thirty seconds; an explicit
eighty-second window covers the observed late PTP registration while the outer
120-second watchdog lease bounds the trial. The diagnostic transport never
asserts readiness, enables a pull-up or reports packet success. Production has
no automatic USB start or new watchdog.
