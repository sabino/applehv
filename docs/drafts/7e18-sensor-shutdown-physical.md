# Physical 7E18 sensor shutdown

The finite sensor shutdown sibling completed on the real PinePhone through
stock launchd shutdown, sync/unmount, native drain and direct EL2 reset. The
closed run report records automatic eMMC Jumpdrive recovery in **78.210 s**,
remote capture acknowledgement, UART reader release and automount resumption.
This is an unattended raw-sensor/lifecycle gate, with no owner hand test.

The exact profile is `iphone313-emmc-sensor-shutdown1`, manifest SHA-256
`9c3b652dd6ddbcf3b646107d04ed9771771144709ba3107cfeb74c0a04b39342`.
Its frozen sources, all profile files and 15 loader hashes were independently
rechecked. Early WDOG0 is 16 s, the pet lease is 120 s, recovery uses RTC F,
and guest writes use the existing RAM COW. Stock sensor HID remains disabled.

The closed UART establishes this order. Times are the first host capture chunk
containing each complete line; serial and transport delays are included.

| Event | Host receipt, s | Evidence |
|---|---:|---|
| Live span / sensor RUN | 33.018 / 33.069 | Five pages admitted; mode 1, limit 100, rc 0 |
| Finite LIMIT | 47.647 | 100 attempts, 100 samples, no ready wait, cleanup 0 |
| Launchd request | 48.331 / 48.345 | Request then PID-1 reference / SIGTERM 15 |
| Parent shutdown continuation | 66.463 | USB input end: error 0, active 0, pending 0 |
| Stock sync / unmount return | 67.328 / 67.381 | Both real stock calls returned |
| Busy buffers / native drain | 67.403 / 67.436 | Both zero |
| Final net / qualified EL2 reset | 67.460 / 67.494 | Drained two-second net armed; ESR `4a005253` |
| Subsequent SPL / Jumpdrive choice | 69.265 / 74.960 | Tow-Boot 2023.07 mmcboot; selector starts Jumpdrive |

Parent CLEANUP and CLEAN_STATUS execution is a **source-backed inference**.
The known guarded RUN and LIMIT precede the unique USB-end success continuation
in the frozen `ahv_native_power_shutdown`. Parent admission close, explicit
sensor CLEANUP and cached CLEAN_STATUS all precede it; any failure panics and
returns before that continuation. There is no direct clean-status success log.
The request worker is `e0658220`; stock shutdown runs on `e068f110` and reports
the same init-process reference `e06b5d68`. This is the asynchronous launchd
route, rather than calling BSD boot from the admitted sensor callback.

All 100 raw records match the report, have consecutive sample numbers and
strictly increasing counter ticks. At the reported 24 MHz they span
**14.468132 s**, an observed diagnostic interval rate of **6.842625 Hz**.
Intervals are 112.290–209.088 ms, mean 146.143 ms. Mean X/Y/Z are
2697.28 / 441.44 / 67299.36 Q16 g (0.041157 / 0.006736 / 1.026907 g).
This does not measure sensor ODR, calibration or rotation across orientations.

The finite driver reports cleanup 0 with MPU/TWI/STOP pending flags zero.
The later parent route passes its separate cached clean-status contract; it
does not prove callback join or module unload. References remain resident until
reset. Stock rotation is unaccepted, and this finite run did not record a
touch-client open. `MACH Reboot` is absent: the actual reset evidence is the
qualified EL2 marker followed by SPL and automatic Jumpdrive recovery.

Receipts are under `work/sensor-parent-wrapper-20261007-001/shutdown-physical1`;
the closed capture is `work/emmc-boot-20261006-001/sensor-shutdown1-run1`.
UART SHA-256 is
`cbbd7185ab5e532e071d7d75e4068ea33d1940e5a3ce384a9d04c2597c19213f`.
Full protected-region/data/photo recovery is a separate root-owned readback;
this analysis did not access the phone or attest those bytes.
