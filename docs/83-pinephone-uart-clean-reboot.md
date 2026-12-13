# 83. UART-requested clean reboot for longer phone observations

The native display trial can run without the three-minute cutoff. A delayed
XNU thread call polls A64 UART0 every 250 ms for the 14-byte
`!AHVRB-4A102!` token and calls the existing BSD `boot(RB_BOOT, 0, NULL)`
callback. This is a clean-reboot command, not a guest shell. In
`--uart-reboot-only` builds the configured timer is armed only if listener
setup fails; a healthy listener has no automatic reboot deadline. The
watchdog restart hook remains the final reset path after BSD unmount.

The phone Apple tree originally exposed `uart0` at the real A64 UART0 MMIO
address `0x01c28000` as `uart,s5l8900x`. AppleS5L8900XSerial attached in the
first physical UART-command trial. Its Samsung UCON register at offset 4
overlaps A64 UART IER. The first trial stopped printing after host RX and did
not reach either command acknowledgement or the five-minute fallback. The
live A64 UART0 interrupt is GIC SPI 32. The corrected phone tree changes only
the equal-length `uart0/compatible` property to `uart,disabled`; the tracked
`scripts/disable_pinephone_legacy_uart.py` reproduces the exact eight-byte
edit from a hash-pinned private source tree.

The UART listener now masks SPI 32 and clears inherited UART0 IER before
accepting RX. Its 20-second heartbeat prints IER, SPI-32 enable state and
re-mask count. The nonsecure IRQ callback masks and EOIs any unexpected
non-spurious INTID, records the first ID for a one-shot thread-context log,
and returns instead of parking the CPU. SGIs cannot be masked through the
GIC distributor, and special/spurious IDs receive no EOI. The FIQ timer
callback remains timer-only.

The corrected five-minute physical gate captured
`spi32_before=00000001 after=00000000 ier=00000001`: masking was actually
needed on the phone. A harmless RX byte did not stop the idle or UART
heartbeats. The full token was accepted, `MACH Reboot` appeared, and
Jumpdrive returned six seconds after the host request. The subsequent full
512 MiB data copy had its HFS clean bit set and passed `fsck_hfs -dfn` with
exit 0; the root partition SHA-256 remained
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
UART0 IER still read 1 in that gate because U-Boot had left it enabled.

The remote-only build explicitly clears IER. It passed a QEMU run with the
original `IOMobileFramebufferUserClient`, accepted the UART token, reached
`MACH Reboot`, and left the snapshot-backed card unchanged. Its first phone
run logged `spi32_before=00000001 after=00000000 ier=00000000` at listener
startup. Ten subsequent UART heartbeats retained `ier=00000000 spi32=0
remask=0` beyond the old three-minute cutoff. The host requested a reboot,
and Jumpdrive returned about six seconds later. Its complete post-run data
copy had the clean bit set and passed fsck with exit 0; the root hash was
unchanged. A subsequent roughly 15-minute remote-only phone run showed the
Connect-to-iTunes image, then a backlit black panel while UART heartbeats
continued. A short physical Power press did not restore the image; the
PinePhone buttons have no native input binding yet. The host UART capture had
a 2-minute-40-second gap after its capture process exited, but guest counters
continued across it. The reboot token subsequently produced `MACH Reboot` and
Jumpdrive returned in about five seconds. Jumpdrive reported 26% battery and
3.732 V after the run, down from 28% before it. The full 512 MiB data copy
had SHA-256
`19ff0bd9c65c9a83c129da014637936987e3de2d4c40457d83f1408bda2fdaf9`,
the HFS clean bit set, and `fsck_hfs -dfn` exit 0. The root hash remained
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
The black panel is consistent with the QEMU-observed SpringBoard dim path,
but this phone run did not trace the later submitted frames, so its precise
cause remains open.

To watch a live boot, start a new append-only capture with
`python3 scripts/capture_pinephone_uart.py --out work/uart-long.raw`, then
`tail -F work/uart-long.raw`. After the listener-ready line, request the
clean reboot with
`python3 scripts/request_pinephone_xnu_reboot.py --uart-log work/uart-long.raw`.
The sender requires a fresh capture from this boot and waits for the
acknowledgement, `MACH Reboot` and Jumpdrive return. Do not run a second UART
reader against Jumpdrive while capture is active: readers race for the same
serial bytes. Stop capture before Jumpdrive shell commands.

Private captures, exact build reports and AHVBOOT rollback receipts are under
ignored `work/native-uart-reboot-20260928-001/`.

On 29 September, Jumpdrive was running over UART but its USB gadget reported
`not attached`; the laptop therefore had no phone disk. Through the bounded
Omega2 serial shell, writing `peripheral` to
`/sys/class/udc/musb-hdrc.2.auto/device/mode` restored enumeration. The
readbacks were `b_peripheral` and `configured`, and the laptop then exposed
both the eMMC and microSD Jumpdrive disks. The durable
`scripts/pinephone_jumpdrive_uart.py --ensure-usb` command performs that
conditional recovery and verifies the host eMMC and microSD disk identities.
`scripts/stage_pinephone_native_bundle.py` calls it before validating and
staging a hash-pinned AHVBOOT bundle. The UART shell remains usable even when
the USB gadget is detached; do not infer that the phone is off from an empty
host `lsblk` result. Do not mount the same partition from both the phone and
laptop while staging. The host automatically mounted eMMC data read-write on
this reconnection; it was unmounted before any further volume read. The
staging tool refuses host mounts of root or data and reads their exact hashes
through Jumpdrive UART, because the regular laptop user cannot open the raw
USB block nodes. AHVBOOT alone stays mounted on the laptop for boot-file
staging.

The staging manifest defaults to `native`. An explicit
`"profile_directory": "profiles/iphone313"` selects an existing isolated
profile instead; names must have exactly the `profiles/<slug>` form and no
symlink components. Profiles also allow `policy.bin`, `module.bin` and `manifest.json`.
Stage only the changed files with their current and candidate hashes. The
same USB/media preflight, verified copies, rollback and free-space reserve
apply, and rollback directories stay in the selected profile. Record the new
AHVBOOT baseline after staging; its intentional file and FAT changes cannot
be compared to the preceding whole-partition hash as unchanged.

## Production watchdog and verified rollback archives

The accepted native input module arms A64 WDOG0 for the verified 16-second
reset interval. Its timer-IRQ hook reloads the watchdog during normal running;
BSD shutdown status stops reloads so a stuck shutdown can return to recovery.
The panic path likewise stops normal petting. This is stall/panic recovery,
not thermal or battery supervision. QEMU controls exercise deliberate panic
and shutdown stalls; physical normal runs record live IRQ petting and clean
BSD/Mach reboot to Jumpdrive. The code is in `native_buttons.c` and the
[watchdog IRQ patch builder](../scripts/patch_pinephone_xnu_watchdog_irq.py) and
[PSCI restart builder](../scripts/patch_pinephone_xnu_psci_restart.py).

After a successful boot, take the full read-only data-volume copy and check
UART/host hashes, clean bit, fsck exit 0 and unchanged root. Only then use
`stage_pinephone_native_bundle.py --archive-after-check ... --archive-dir ...`
with the current and last-known-good `--keep-rollback` folders. It hash-verifies
older backups on the host before removing them from the 128 MiB AHVBOOT volume.
Current and last-known-good boot backups remain on the phone. Neither a
partial transfer nor a failed integrity report permits pruning.
