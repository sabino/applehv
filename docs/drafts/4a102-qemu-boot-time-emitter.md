# 4A102 BOOT_TIME emitter: single static inspection

The missing milestone is now localized to successful startup-command completion
and an ASL record, rather than launchd's first instruction. The runtime failure
in [the regression frontier](4a102-qemu-boot-time-frontier.md) remains open.
No additional boot, source implementation, guest-text modification or weaker
acceptance was performed.

Original `iphone-4a102-preparation-001/rootfs.hfs` has SHA-256
`14fbd2206049e6d48a17791a92c1ddda0ff82a71638f0b9bfdb4107dcc576b90`, matching
the accepted profile's recorded root-source hash. Only `sbin/launchd` and
`usr/lib/libSystem.B.dylib` were extracted to a new ignored directory. This is
static source-filesystem evidence, not a saved live-process memory image.

| Original file | Bytes | SHA-256 |
| --- | ---: | --- |
| launchd, source-cache version 152.0.0.11 | 98,688 | `efa9d1b45618cb3a9a22a1f85a8e8602cc36d6b0751455ac1d2f0d8b8a68ebf4` |
| LibSystem, Libc 431.0.0.38~53 | 1,394,332 | `2448b6efc012a5a1f18e3079b5e1e3e4103d3693fd06ab19c9157c54c7177cd0` |

The original launchd executable contains no literal `BOOT_TIME`. Its
`_init_pre_kevent` (`0xe188`) prepares `/bin/launchctl bootstrap` from the argv
table at `0x14418`, records the startup child and registers its callback.
`_runcom_callback` (`0xdb5c`) calls `waitpid` at `0xdbe4`, with options zero.
The successful path requires the returned PID to equal the stored `runcom_pid`,
then requires both `status & 0x7f == 0` and `(status >> 8) & 0xff == 0`.
Only that path calls `_logwtmp` at `0xdc30`, with arguments `~`, `reboot`, and
an empty host string. Launching SpringBoard or syslogd does not independently
establish that the startup command has exited and been reaped successfully.

LibSystem's Thumb `_logwtmp` (`0x30045080`) recognizes those arguments, creates
a type-2 record at offset `0x128`, obtains the current timestamp at offset
`0x12c`, then calls `__utmpx_asl` at `0x30045110`. In that original function
(`0x30081120`), type 2 indexes `BOOT_TIME` at `0x300e37ec` through the string
table at `0x3800302c`. It formats the message and sets its ASL Message field at
`0x30081362`, then calls `_asl_send` at `0x3008136a`. Allocation failure can
return before emission, and this caller does not check `_asl_send`'s result.
This path does not itself write the UART or console.

These original branch and call sites explain why later launchd shutdown
messages cannot prove delivery of the earlier BOOT_TIME record. The archived
control shows that the record can reach the console. The fresh and earlier
failed-marker logs have neither the startup child's exit/reap status nor
an observation of the relevant ASL entry/return. The observed initial PID 2
`launchctl` is consistent with that startup command, but there is no saved
PID 2 stack or exit status to close the causal chain.

The smallest remaining fact is whether that child completed with exit zero
and launchd reaped it. If yes, the next boundary is ASL record construction and
send/delivery. If no, the frontier is the startup-command completion path.
The static pass cannot choose between those cases; it is parked without
another blind boot, patched log statement or invented success marker.

Receipt:
`work/legacy-production-fresh-regression-20261007-001/boot-time-static1/receipt.json`
(SHA-256 `a0911c05adcee8772f4039bd2342ca7b512152d99894e4a374cbf529f385d8c4`). It preserves the extraction provenance,
original file hashes, numeric control-flow facts and focused private
disassembly. Only this original analysis document is suitable for commit;
extracted binaries and Apple instruction listings remain ignored.
