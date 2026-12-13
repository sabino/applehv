# 4A102 QEMU BOOT_TIME frontier, 7 October 2026

The fresh accepted-payload regression reaches the root volume, the stock display
client, manual Camera interface publication and `MACH Reboot`, but its literal
launchd `BOOT_TIME` acceptance remains **failed**. This read-only follow-up ran
no QEMU or hardware, changed no payload, and did not lower that gate.

The archived control is
`work/emmc-boot-20261006-001/legacy-production-regression1`; the fresh run is
`work/legacy-production-fresh-regression-20261007-001/run4`.

| Observation | Archived control | Fresh accepted payloads |
| --- | ---: | ---: |
| Root mount, host seconds | 1.21 | 1.27 |
| `BOOT_TIME` | 18.24 | absent |
| Manual Camera interface publication | 20.45 | 20.16 |
| Stock display client | 35.09 | 33.12 |
| UART reboot token | 100.00 | 100.04 |
| `MACH Reboot` | 102.43 | 103.30 |
| Guest kernel panic / Camera replay | absent / absent | absent / absent |

Both protected 1 GiB before/after hashes are
`c6b2ecfc31b277373fbcb2bcdafe1e298e4fa501102cfd8829e25f84f8f73c32`.
The fresh run independently rehashed every recorded source asset unchanged.
Its intentional watchdog-off timer is authenticated by the archived scoped
receipt and exact original guarded generation recipe; only a new QEMU-only
clone corrects the old copied manifest's stale watchdog-on timer pin.
The archived control did not pin its QEMU executable hash, so identical
historical executable bytes are not established by identical recorded argv.

The observed difference is a missing log milestone, with a changed scheduling
order. Both UARTs launch the same PID 1–27 service set, including `launchd`,
`SpringBoard`, `syslogd`, `notifyd` and `mediaserverd`. The control prints
`launchd[1]: BOOT_TIME` at UART line 1619, immediately after those initial
services; the fresh run omits it but later prints eight stock launchd shutdown
messages (lines 2303–2338), versus one in the control (line 2278). Launchd
execution and continuing console delivery are therefore observed. Whether its
BOOT_TIME emitter was skipped, delayed, or lost through an individual logging
path remains unknown. Service launches alone do not establish that milestone.

The largest trace-count difference is separate from initial startup: EL2
prefetch exceptions number 5,326 in the control and 64,828 in the fresh trace.
Both enter that sequence after a request from ELR `c06d7910`, then fault at
EL2 vectors `600` and `200`. EL0 prefetch exceptions are much closer:
11,437 versus 12,143. This common reset-request fault sequence and different
host stop timing cannot explain BOOT_TIME by themselves. `MACH Reboot` proves
reaching the stock reboot marker; these captures do not prove a completed
virtual reset or a physical reset.

The earlier `legacy-qemu2` and `legacy-qemu3` captures also miss BOOT_TIME,
with reboot tokens at 75.08 and 135.10 seconds. They use the different
`profile-legacy16` CPU/partition-policy fixture. Their 5/40-second snapshots
show native cache-helper PCs and progressing diagnostic counters, ready magic
`4135334c`, status zero and no recorded lifecycle failure. QMP records host
STOP/SHUTDOWN; none of those snapshots identify a launchd stack or BOOT_TIME
emitter. The fresh accepted-profile run has no CPU/policy snapshot at all.
A simple short settling window is not an established explanation; another
longer blind boot is not justified.

The recent blocker comprises **three completed guest boots** missing the
marker, two host-only QEMU start failures (missing initializer / Unix socket
permission), and two preflight stops (stale timer metadata / private harness
argument count): seven named attempt directories. The archived passing control
is an additional boot, not a fourth unsuccessful attempt. No further boot is
queued for this blocker.

The smallest next fact is the immutable 4A102 launchd BOOT_TIME emitter's
actual branch and logging contract. Static inspection plus any existing saved
local log can establish whether it is merely a delivery problem; a future
separately scoped PID 1 stack snapshot may be necessary if that remains
unknown. No Apple code patch or synthetic BOOT_TIME message is proposed.

The machine receipt is
`work/legacy-production-fresh-regression-20261007-001/boot-time-frontier1/receipt.json`
(SHA-256 `94650ca6d5e6624a4c1490e2d68e52f24c71410bb699fbb29d2ccbe08fb89390`).
It contains source hashes, UART line evidence, exception counts, QMP events,
original CPU-layout provenance, decoded snapshots and the explicit unknowns.
