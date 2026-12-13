# 7E18 sensor stream2: first guarded physical run

2026-10-07. Read-only analysis of the closed PinePhone UART capture from
`iphone313-emmc-sensor-stream2-normal1`. No hand test was performed. This helper
did not access hardware or change source, profiles, or staging.

The live span gate passed before the first sensor bus mapping. All five pages
`c0880000..c0884000` resolved to `50880000..50884000`. Actual TTBR1 was
`50904018`, TTBCR `2`, SCTLR `00c5383d`, DACR `1`, MPIDR `80000000`, and incoming
CPSR `60000113`. Every page reported L1 `5004040e`, PAR `5000027e`, and no L2.
The short PAR supersection encoding resolves to each exact expected PA using
that page's VA. The guard checked 90 translations and 85 table words.

This establishes the current kernel sensor span and its checked table aliases
at admission. It does not establish a complete alias audit or indefinite
mapping lifetime. The successful original wrapper and diagnostic execution
also close the earlier uncertainty about whether this slot can actually run
under the enlarged-RAM profile.

Capture chronology is unambiguous: span at line 213, five page records through
218, bus maps from 219, successful MPU open at 222, mode-1/100-attempt start at
223, samples at 225–348, driver cleanup at 349, and finite limit at 350.
WHO_AM_I was `68`; the initial snapshot had power1 `40`, power2 `00`, and
accel-config `00`. The temporary wake succeeded.

There are exactly 100 successful samples, consecutively numbered 1–100, with
strictly increasing 24 MHz timestamps and no sample errors or ready waits.
The driver's values are **Q16 g**, produced by multiplying signed MPU output
by four at the ±2 g range; they are not unscaled sensor LSBs.

| Axis | Mean Q16 g | Range Q16 g | Mean g | Range g |
|---|---:|---:|---:|---:|
| X | 2718.56 | 2096–3120 | 0.041482 | 0.031982–0.047607 |
| Y | 406.72 | 0–960 | 0.006206 | 0–0.014648 |
| Z | 67281.92 | 66128–67920 | 1.026641 | 1.009033–1.036377 |

Mean vector magnitude was 1.027507 g. First-to-last duration was 14.562433 s;
sample intervals ranged from 111.230 to 225.131 ms, averaging 147.095 ms.
The observed callback sample rate was 6.798 Hz. This is not a measurement of
the MPU's hardware output rate. The stable gravity-dominated values do not
prove calibration, orientation transitions, or stock rotation.

Finite-driver restoration passed: `attempts=100 samples=100 ready_wait=0
cleanup=0`, preceded by `AHV_MPU_DIAG_CLEANUP rc=0 M=0 T=0 STOP=0 last=0`.
These records prove the original driver restored its retained MPU/TWI state.
**Parent CLEANUP/CLEAN_STATUS was not executed:** this trial ended through the
watchdog, not `native_power_shutdown`. Parent shutdown acceptance remains open.

The root's closed run report records automatic Jumpdrive recovery in 154.018 s,
no panic, released UART reader, and restored automount. Protected-region
readback is a separate root-owned check, not established by this analysis.

Evidence: `work/emmc-boot-20261006-001/sensor-stream2-normal1-run1/uart-live.raw`,
SHA-256 `4a6ecccb0b8c471cd960ceedf0551d3c1f25e499513d01263611cf326bc1b31a`.
Independent parsed statistics and chronology:
`work/sensor-parent-wrapper-20261007-001/physical-span-analysis1/analysis.json`,
SHA-256 `8170edd399bd12e7f855eb0a2321b743b1865a08b1f7d80fd11f41688ca2ef0d`.
