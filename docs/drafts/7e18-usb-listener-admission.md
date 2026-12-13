# 7E18 USB attachment after lockdownd readiness

The combined physical diagnostic showed stock usbmuxd's first connection
preceding lockdownd's TCP62078 listener. The opt-in native controller policy
keeps MUSB SOFTCONN clear until the independent kernel observer reports a
valid listening TCP socket belonging to the exact lockdownd process. The
observer requires a healthy lo0/127.0.0.1 and an ANY or loopback bind. Failed,
overflowed, exiting-process or mismatched-incarnation samples are not ready.
Readiness is the last completed copied census, not an instantaneous socket
lookup. The diagnostic keeps25 samples at roughly five-second intervals.

The original24MHz counter supplies a180-second fallback from transport
initialization. Bus resets do not restart that deadline. If attachment has
already happened when the listener becomes ready, one real stock-family
DISCONNECT, electrical OFF and queue drain precede a20ms nonblocking gap.
Reattachment requires a fresh genuine FAMILY_CONNECT request. Readback,
drain or admission failures remain errors. Physical cable observations are
unchanged; the recycle does not permanently stop the controller. The20ms gap
is an original conservative policy, not a claimed silicon electrical minimum.

`AHV_USB_LOCKDOWN_CONNECT_GATE=1` enables this exact-profile integration;
`AHV_USB_LOCKDOWN_LISTENER_OBSERVER_ENTRY` is linked and pinned against the
observer receipt. The separate `AHV_USB_PINE64_IDENTITY=1` selects manufacturer
PINE64 and product PinePhone v1.2a. VID05ac/PID1290, interface layout and the
synthetic40-hex serial remain unchanged. Default objects retain byte identity.

The trial retains early WDOG0, RTC T/F recovery and RAM-only guest writes.
It has300 seconds of USB activity, a600-second outer pet lease, and the
independent16-second reset before bounded diagnostic output. Production
watchdogs remain off. Continuous UART and ordinary-user usbmon cover the run.
The owner-authorized passwordless usbmuxd restart is a host fallback only
after a positive listener marker; normal phone-side attachment is tested first.

Acceptance proceeds through actual Linux descriptors, stock usbmuxd listing,
stock GetValue identity, local Pair/Validate, paired ideviceinfo, syslog relay,
and reading an existing photo through AFC. A predicted UDID or synthetic test
is not acceptance of those services. Actual results are recorded separately
in validation and UNATTENDED-REPORT.

The first physical boot passes the listener-before-attach ordering and all
local services. One post-listener host usbmuxd restart was used. Actual stock
GetValue UDID matches USB serial; restricted identity keys return
GetProhibited before pairing and their expected values afterward. AFC reads
the real Camera Roll JPEG, not only its poster image, and matches the accepted
hash. Automatic recovery and all protected checks pass on that first boot.
The identical second boot confirms stock UDID stability and repeats all
services, but initial host ValidatePair still times out (libimobiledevice −7)
before the authorized restart. Its stock log terminates the usbmuxd connection
after no further message arrives; the exact missing transport request/response
is not identified. Second-boot automatic recovery and full readback pass all
12 protected intervals and 812 boot files and 7E18 HFS/FAT; FAT bytes are identical
between the boots, and automount is restored. The original
strict usbmon result remains incomplete; service success does not prove full
capture, clean driver unload or production pairing persistence.
[Physical receipt](../../validation/pinephone-usb-local-services-2026-10-07.json).
