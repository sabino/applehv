# 10B500 startup version call: stock no-op before the working UART

7 October 2026. AHV-058. One bounded read-only pass over the preserved
iPhone2,1 firmware, existing UART adapter and closed PMGR-publication run.
No build, guest run, hardware access, network request, firmware download or
source/guest-text modification was performed. Original instruction listings
and hash receipts remain in ignored
`work/10b500-banner-static-20261007-001/`.

The inspected startup version-use already reaches a stock **no-op**, before
IOKit and the current Buttons panic. It does not have an output route to repair
with a boot flag or UART provider. The normal Darwin banner remains
**unaccepted**; this finding does not turn panic metadata into a banner.

## Actual original call and gates

The original decoded kernel is SHA-256
`ec4787ac012567f9c10ba2d5ab611058545bce7e17cd95ef310eba94bfca9b78`.
Its exported `_version` is at `0x802d1c5c`, and the pointer at `0x802d20f4`
resolves to it. The literal identifies Darwin 13.0.0,
`xnu-2107.7.55.2.2~1/RELEASE_ARM_S5L8920X`.

The Thumb startup function at `0x802b7ef8` computes that pointer slot and loads
the version into `r1` at `0x802b7f1a`. It sets `r0` to zero at `0x802b7f22`,
then calls `0x8001ff08` at `0x802b7f24`. The original eight-byte target
only preserves/discards the varargs registers and returns zero. It performs
no memory read, conditional gate, indirect callback or output call. The
adjacent routine at `0x8001ff10` is also a no-op; neither is the exported
`_printf` at `0x80020a60` or `_kprintf` at `0x8027c018`.

The source name and original compilation policy of these private no-ops are
unresolved. Thus the evidence establishes an inactive **startup version-use**;
it does not justify assigning a guessed printf/logging API name or claiming
the source format was `%s`. The version-load and no-op bytes are identical in
the original Mach-O and the preserved staged kernel. They are outside all
recorded adapter changes.

The existing PMGR run's `qemu.log` already decodes the version load,
zero first argument, call, complete no-op target and following startup block
(lines 9,586–9,608). This precedes platform-service publication. Waiting for
Buttons startup to finish cannot make this particular call print.

## The preserved console route is active

The run's actual boot arguments are already `-v serial=3 debug=0x8`.
Stock initialization at `0x8027bf64` parses `debug` and tests bit `0x8`;
the taken branch at `0x8027bfb6..0x8027bfc2` clears the kprintf-disabled
global at `0x802ee884`. Successful serial initialization installs
`_serial_putc + 1` (`0x8027bffd`) in `_PE_kputc` (`0x8033faf4`).
The real `_kprintf` tests that disabled global, formats through its stock
printer and dispatches through `_PE_kputc`. These gates do not occur in the
startup no-op described above.

The real `_printf` retains its stock formatter and console callback.
Console dispatch at `0x8008e064..0x8008e06a` uses the selector at
`0x802dc210` and an eight-byte entry in `_cons_ops` (`0x802dc1fc`).
Both existing putchar slots, `0x802dc1fc` and `0x802dc204`, select the same
original adapter at `0x8027c139`. The preserved trace decodes that dispatch
into `ios6_console_putc`; stock iBoot, corecrypto, driver and panic messages
are present on UART. Its shared implementation maps modeled A64 UART0
`0x01c28000`, polls the real THRE bit and writes its transmit register.
No missing early-console provider has been found in this inspected route.

## Recorded evidence and next fact

| Preserved PMGR-publication artifact | SHA-256 |
| --- | --- |
| Staged kernel | `898f34c7546e6a60abc5727de569b3f5ba3563da553348c3a64745f200524734` |
| `pmgr-report.json` | `34fc827b33e52bf5aafb3d11b98277d1fbfbbe58a01909263566d3a2c3804e9c` |
| `uart0.txt` | `dccbd65510b73038337f51b63775d7b0d3b1cb3201280566bedbc1051cf0e47d` |
| `qemu.log` | `75f5bb17eda6b4a000024b670c8489bf5d7e162cd02433f50028f0f519a67d4f` |

The closed run reaches timer IRQ/return counts 243/243 and 57 stock thread
changes, then the genuine stock `AppleM68Buttons::handleStart` panic for
missing `function-button_hold`. Its version appears in the separate panic
metadata path, including a version use at `0x80018316..0x8001832c`.
Root, launchd and normal banner acceptance remain false.

The smallest banner-specific next fact is the original linked/source contract
for the private no-op, or an independently located **active stock non-panic
version-to-output call**. No alternative active banner route was verified
in this bounded startup pass. The boot flags inspected here cannot activate
an unconditional no-op. Do not spend another banner-specific boot on flags,
add a provider solely to manufacture this line, insert a replacement message,
or weaken the normal-banner classifier. The independent truthful Buttons
provider frontier remains as recorded in the
[button-hold study](10b500-button-hold-frontier.md).
