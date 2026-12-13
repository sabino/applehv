# 88. Native Settings brightness bridge

The native display service now exposes the original HID display contract on
its existing `AppleH1CLCD` service: `backlight-control = true` and
`IODisplayParameters.brightness` with min 0, max 1000 and initial value 500.
The original IOKit `__IOHIDEventSystemCreate` matches the boolean property;
`__IOHIDDisplayCreate` reads these three numeric fields and normalizes them.
Its physical-brightness setter sends `brightness`, `FadePeriod` and
`backlight-level` through `IORegistryEntrySetCFProperties`.

The display `setProperties` replacement validates the dictionary and numeric
arguments, then applies the requested level through the existing PinePhone
panel PWM binding. It records the value only after a successful hardware
update. While blanked, it records the next wake level without lighting the
panel. Values outside 0–1000 and malformed arguments fail. Requests without
brightness retain the original statistics handler. `FadePeriod` is accepted
as a numeric argument; slider updates apply immediately. The existing blank
fade remains separate.

No PMIC configuration or CPU clock write is added. The source contains
original adapter code; `4a102-backlight-bindings.json` contains addresses,
ABI notes and method-prefix hashes only. The original `OSNumber::setValue`
uses r0=this, r1=low32, r2=high32, explicitly represented by three word
arguments rather than the compiler's aligned uint64 ABI.

Host tests cover updates while blanked, wake at the stored level, zero and
maximum brightness, invalid values, failure retaining the previous value,
and fallback to the legacy handler. `make test` passed 30 CTests and 443
Python tests. The native binding cross-build also passed with warnings as
errors.

The private candidate passed the QEMU original-consumer check at the pinned
`__IOHIDDisplayCreate` code: the live brightness dictionary contained
min=0, max=1000 and value=500. The same run attached the framebuffer client,
requested a UART clean reboot at 60.2 seconds, reached `MACH Reboot` at
65.8 seconds and exited with a clean data bit. Logs are retained in
`work/native-brightness-20260930-001/qemu4/`. One earlier longer QEMU start
reset without a clean shutdown; its cause remains unresolved.

This earlier QEMU gate established consumer discovery and host setter
behavior. Physical trials 16 and 18 below subsequently checked the slider,
visible minimum and blank/wake path, followed by clean reboot and integrity.

A later combined QEMU run also recorded original consumer requests at levels
975, 0 and 1000 reaching the native setter, followed by a clean reboot. This
confirmed the request path beyond initial discovery before the physical gate.

## Physical slider and visible minimum

Physical trial 16 confirmed that the Settings slider changed the panel.
Native requests ranged from 160 to 950 during the drag. The user also
reported that brightness below approximately halfway became fully dark.
The trial completed a UART clean reboot, clean data bit and fsck, with the
root hash unchanged.

The revised service maps the OS range 0..1000 to hardware 189..1000, using
rounded linear interpolation. The 189-per-mille floor comes from the
primary PinePhone Jumpdrive device-tree minimum 0x306 of maximum 0x1000.
The registry continues to report the OS value. Explicit blanking, its fade
and service stop still reach hardware zero; wake restores the mapped level.
Host controls check zero, midpoint, maximum, blanked updates, failure and
wake. All 30 CTests and 447 Python tests pass.

The revised QEMU candidate recorded requested=0/hardware=189, requested=975/
hardware=980 and requested=1000/hardware=1000, while the blank fade reached
zero. It attached the original framebuffer client and completed a clean
reboot with a clean data bit. Evidence is retained in
`work/native-brightness-20260930-001/qemu10-floor/`. The user missed trial 17; it completed a clean reboot and integrity check
without an interactive visual result.

In trial 18, the user confirmed that minimum brightness stayed visible,
midpoint/maximum changed the panel, and Power fully blanked and woke it.
UART recorded original requests near the bottom (for example 7 → hardware
195), through the middle (354 → 476), and near the top (950 → 959).
This establishes physical slider and blank/wake acceptance. The trial returned through a clean UART reboot. Its full read-only data
copy matched the UART hash, retained the clean data bit, passed fsck and
confirmed the unchanged root hash.
