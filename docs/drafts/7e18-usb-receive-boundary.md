# 7E18 encrypted preflight receive boundary

AHV-036 remains open for automatic usbmuxd discovery without a host restart.
The accepted local services work after the recorded restart fallback. Three
boots report the same stock synthetic UDID; the third also passes a read-only
ifuse media mount/read/unmount and attempts idevicebackup2. Stock 7E18 supplies
mobilebackup, not mobilebackup2; the latter service is rejected as Invalid
configuration. See the committed ifuse validation.

The first preflight succeeds through clear Pair, StartSession and the TLS
handshake. Full host captures show successful complete OUT URBs for the first
encrypted request, followed by no device TCP response before timeout. On one
boot it is a 4696-byte OUT; on another, 147 and 4585 bytes. This does not prove
that the stock family received or consumed those bytes. No TLS policy or Apple
userland code is changed to advance the experiment.

## Original diagnostic

`AHV_USB_RECEIVE_EVIDENCE=1` records the real EP2 OUT descriptor boundary in the
original native provider. After each existing `writeBytes` call returns, it
records its returned copy count and computes FNV-1a over the existing PIO source
chunk. It adds no descriptor operation or MMIO. Completion records include the
actual byte count, original synchronize/complete results, and callback status,
before the stock family callback releases the request. No payload is retained.
All mutation and freeze occur under the existing controller command gate;
formatting happens outside it during the independently guarded final dump.

Storage holds at most 32 active request keys and the first 64 completion
records. Overflow and unmatched operations are reported; omitted records are
never reconstructed as successes. The key is cleared on completion, so reuse
does not merge two requests. Flags mean: 1 duplicate active prepare; 2 offset
mismatch; 4 copied count mismatch; 8 invalid source/count; 16 source exceeds
requested length; 32 actual completion differs from accumulated source length.
FNV32 is a localization checksum, not a cryptographic identity check. A source
match and successful method results do not prove descriptor contents or stock
BSD/TLS consumption.

The diagnostic build is 127533 bytes in the existing 128 KiB USB slot. The
stock observer, listener attach gate, PINE64 strings, synthetic identity,
RAM-COW and finite trial watchdog/RTC recovery are unchanged. Normal profiles
omit the diagnostic. The trial forbids the host restart fallback, so it cannot
turn fallback behavior into automatic-preflight acceptance.

## Verification

All 66 CTests and 803 Python tests pass using the preserved Unicorn dependency.
The fresh strict 1.1.4 QEMU boot/reboot regression passes. Earlier attempts
failed because the shell lacked that dependency or denied QEMU socket binding;
their original failure logs remain in ignored work. Repository audit passes.
The router dry-run/publish/restore and protected AHVBOOT-only staging pass.
The physical trial enumerates at 129.762 seconds after the listener marker.
All 47 non-empty receives (15798 source bytes) match captured host OUT checksums
and have full copy counts and successful synchronize/complete results. The
first encrypted 4696-byte request is ordinal 45: 74 writes, zero flags. Four
zero-byte cancellation completions are recorded separately. All 51 records fit
without overflow or unmatched operations. Automatic preflight still times out;
no host restart is used. The phone recovers automatically at 388.814 seconds.

The first recovery retained an incorrect prior-router reference and failed its
strict file-tree comparison, despite matching protected hashes. The corrected
exact-bundle recovery passes all 12 intervals, 831 boot files, FAT/HFS and
protected photos; automount is restored. Whole usbmon ownership completeness
remains false at recovery cutoff, with no claim that unknown URBs were captured.
[Validation](../../validation/pinephone-usb-receive-boundary-2026-10-07.json).

## Descriptor readback sibling

An additional opt-in, AHV_USB_RECEIVE_READBACK=1, reads at most the just-written
64-byte chunk through the descriptor's existing readBytes method. It runs only
for a tracked EP2 request after a full write return; frozen/untracked requests
do no extra read. The helper compares every returned byte and records compared
counts. Flag 64 marks invalid/short readback; 128 marks a different byte. This
changes diagnostic cache/read timing and remains separate from production.
Readback metadata uses ABI 2; the source-only ABI 1 capture above is preserved.

The 128437-byte sibling passes the same 66 C/803 Python checks and a fresh
strict 1.1.4 regression. On the phone, all 49 non-empty transfers compare
byte-for-byte with descriptor readback, without short reads or mismatches.
The first encrypted request is split into 110, 73 and 4585-byte receives, each
matching both host source checksum and destination readback. All 53 completion
records fit; four zero-byte cancellations remain separately recorded. Normal
usbmuxd discovery still times out, with no host restart.

Recovery completes automatically at 388.784 seconds; all 12 protected intervals
and 850 boot files, FAT/HFS and photos pass; automount is restored. This narrows
the fault past the descriptor bytes observed by its API, not past stock mux or
BSD/TLS consumption. Next: scoped kernel receive/socket evidence and the actual
USB worker, whose blocked state is not represented by main-thread samples.
[Readback validation](../../validation/pinephone-usb-receive-readback-2026-10-07.json).
