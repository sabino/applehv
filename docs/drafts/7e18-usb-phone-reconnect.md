# 7E18 phone-side USB retry

AHV-036's first encrypted preflight response remains unresolved. Adding 75s
between the completed 62078 listener census and electrical attach is a timing
experiment, not proof of later authentication readiness. The trial also adds
one timed phone-side reconnect 75s after its first confirmed attach. Host
usbmuxd restart is forbidden in its acceptance probe.

The original transport gate records a confirmed ON timestamp. At the timed
boundary it requests the existing stock-family disconnect and actual MUSB
soft OFF. That path deactivates pipes, aborts real requests and proves pending
queues/callbacks drained before resetting configuration. An unsuccessful drain
is an error: it never fabricates cancellation, frees active dependencies or
permits ON. Real electrical OFF lasts 250ms without a blocking wait. ON then
requires a fresh stock-family connect request and ordinary descriptor/controller
admission. Counter rollback, inconsistent readback, wrong generation or ticket
and failed hardware operations remain closed. This build permits one retry;
the policy rejects configured caps above two. A successful initial preflight
would still receive this diagnostic's timed retry; conditional retry is future
work, not an observation it pretends to make.

The diagnostic sibling retains early WDOG0, the finite 600s timer-pet lease,
RTC T/F recovery and 32MiB RAM-COW. Its 420s active interval leaves recovery
margin; only explicit timed-reconnect builds can select the extended bound,
with a maximum 480s. Defaults retain their 300s maximum and production watchdogs
stay off. Independent final-dump reset remains 16s with pets inhibited. Daily
profiles, physical OS regions, CPU clock and Apple userland text are unchanged.

The receive-path investigation is background work. Its opt-in original observer
replaces only exact-build kernel syscall-table data pointers for recvfrom 29
and recvfrom_nocancel 403. Each wrapper forwards its own authentic three-argument
entry with cancellation/result semantics intact. Evidence is restricted to the
current exact-name lockdownd process and a genuinely referenced accepted
loopback TCP62078 socket. Fileproc references and observer locks end before
blocking stock receive. No user payload is read. At most 96 scalar call records
report lengths, errno/returns and queue counts; overflow/contention are explicit.
An unfinished frozen record means unknown completion, not a proven perpetual
block. The actual current USB worker is held with stock thread/task/map APIs,
then sampled separately from main and CommCenter. All successful stops resume;
release follows periodic freeze and the independent recovery arm.

A 44-sample census retains genuine socket queue options and copied user state.
Only one of eight stored frame candidates is serialized per thread; the printed
cap makes omitted frames explicit. Neither these frame candidates nor a main
thread's saved user PC is a kernel backtrace. No TLS/authentication or listener
success is manufactured by the observer. The USB module is 128733 bytes and the
observer 125716 bytes, both below their existing 128KiB boundaries.

Offline verification passes 66 CTests, 808 Python tests and a strict read-only
1.1.4 QEMU boot/reboot. The router dry-run/publish/restore and AHVBOOT-only stage
preserve older profiles byte-for-byte. The physical trial passes pairing,
paired ideviceinfo, syslog, AFC and read-only ifuse after one phone-side retry,
with host restart disabled. The initial delayed attach still fails discovery.
Automatic recovery passes all 12 protected intervals, 869 boot files and
FAT/7E18 HFS checks; automount is restored and UART is released. The original
strict whole-capture failure remains: boundary ownership is incomplete despite
zero reported drops. [Companion validation](../../validation/pinephone-usb-phone-reconnect-2026-10-07.json).
USB daily promotion, a second no-restart boot and repeated cable lifetime
remain separate gates. Work pauses after this trial at the owner's request.

The bounded first receive records narrow background diagnosis further: on the
first socket, records 34–41 return all 4660 encrypted bytes through the authentic
BSD receive syscall (four 5-byte TLS headers, three 32-byte bodies and one 4544-byte
body), with errno 0 and full requested counts. This does not verify the user's
copied bytes, TLS decryption or message dispatch. The capture retains 96 of 1026
observed calls and explicitly reports 930 omitted calls; omission is diagnostic
capacity, not evidence of lost USB packets. Nine of 44 USB-worker samples have
valid copied user state. The first attempt's post-receive fault remains open;
it is background work after the phone-side retry acceptance.
