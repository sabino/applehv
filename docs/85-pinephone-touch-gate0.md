# 85. PinePhone touch Gate 0

The next touch path uses the original `AppleMultitouchZ2SPI` and
`AppleMultitouchSPI` service, whose user client supplies raw packets to the
stock `MultitouchSupport.framework`. A native Goodix HID pointer event would
bypass that consumer. The earlier static ABI map is in the ignored
`work/native-touch-abi-001/report.md`; no Apple executable or firmware is
committed.

The pinned 4A102 `AppleARMSPIDevice::transferData` core is Thumb at
`0xc015b7ec`. Four overloads at `0xc015b8e0`, `0xc015b910`, `0xc015b93e`,
and `0xc015b970` feed it. The generic method copies three words of
`AppleARMSPICompletion` into its command at offsets `0x44..0x4c`.
`AppleARMSPIController::completeSPICommand` at `0xc015b3a6` uses those
words as callback target, action, and parameter, respectively. The
fallback observer intercepts `enqueueSPICommandGated` at `0xc015b32e`.
Both observers only count and sample pointers; they replay the exact four
displaced Thumb bytes and call the original methods. Phone and QEMU
kernel-build scripts assert those bytes before patching. A nonzero
enqueue count with zero transfer count would suggest a path outside the
generic overload; zero for both would direct attention to Z2 startup and
power state.

The PinePhone Apple tree's `spi2` child has offset `0x05200000` in an
`arm-io` range beginning at A64 `0x01c00000`, resolving to physical
`0x06e00000`. That is a legacy contract address, not A64 SPI hardware.
The two legacy DMA children similarly resolve to `0x01e00000` and
`0x03500000`. The Z2 interrupt specifier `0x9b` refers through its
`gpio,s5l8900x` phandle, so it belongs to the old GPIO provider, not the
A64 GIC. The eventual software responder must feed the original SPI
completion and signal the original driver's event source; an A64 IRQ
substitution would not satisfy this contract.

### Combined Z2 report and ATN plan

Ghidra analysis of the pinned 4A102 driver shows that `deviceGetReportShort`
at `0xc044c778` makes two `e6` transfers. It changes the stage byte from
zero to one for the second transfer without updating the request checksum.
The bridge accepts that exact request and supplies the advertised short
reports as a table: Family ID `d1=81`; sensor `d3={1,15,10,51,0}`
(endianness, rows, columns, BCD version); surface `d9={5000,7500}` as
little-endian 32-bit integers; and zero-valued `d0`, `a1`, and `70`.
The response checksum is recomputed for each stage. `e1` status at
`0xc044d6c8` reports success; the `1c 73` MemRead at `0xc044bbc0` and its
long ACK at `0xc044ba8c` return zero data. The ACK switches from `4b c1`
to `4a d1` at the first verified register write, matching the driver's
immediate post-write ACK expectation. A new accepted raw HBPP download
resets the bridge to `4b c1`; a power-state change can start another
download. Ghidra at `0xc044b79c` shows the HBPP predicate accepts both
ACKs, so the old sticky ACK alone does not prove why it retried. Resetting
the session did let the second physical download reach DATA and EXEC.
Firmware submissions remain
metadata-only and their bytes are never read or recorded.

Interrupt-read delay and repeats (IDs `0x30` and `0x31`) are handled
inside `FUN_c04438a0` with no SPI transfer. A later hardware trace reached
`0xc044d27c`; raw ARM disassembly of its enclosing function at
`0xc044d1a8` proves that this separate short-control write uses `e4`,
followed by the driver's `e1` command-status read. The bridge accepts
that pinned `e4` packet only with its 16-byte length and valid checksum.
Unknown Z2 transfers still return the bounded error.

The frame interrupt can be injected without emulating Samsung GPIO
registers. `FUN_c044677c` creates the Z2 `IOInterruptEventSource` and
stores it at object offset `0x60`, attaching it to its workloop. The
original tree routes flat interrupt `0x9b` through the legacy GPIOIC:
group 4, bit 27, cascading to VIC line 2. No A64 interrupt maps to this
line. `IOInterruptEventSource::normalInterruptOccurred` increments the
pending count at source offset `0x2c` and signals the workloop; its
`checkForWork` then invokes the driver's action. A checked `+0x60` source
pointer can be signaled only after a complete GT917S frame is queued from
the polled thread call. Ghidra confirms `normalInterruptOccurred` at
`0xc014068e` increments the pending count and signals that workloop. A
`0x47` clear inferred from the qemu-ios reference is not confirmed for the
4A102 Z2 path. Ghidra shows `0x47` in the older Z1 result-read setup
(`FUN_c0442f54` / `FUN_c044292c`), while the Z2 driver selects `0xea` or
`0xeb` for its frame command (`FUN_c044bde0`). The bridge therefore does
not accept an unobserved Z2 clear transfer.

The later [mainline Linux Z2 driver](https://github.com/torvalds/linux/blob/master/drivers/input/touchscreen/apple_z2.c)
independently illustrates a 16-byte `0xeb` interrupt-data request followed
by a separate packet read, without a `0x47` clear. Its reply encoding is
for newer hardware, so the 4A102 Ghidra analysis controls this bridge.

Jumpdrive's live Linux driver reports `gt917s` at I²C bus 0, address
`0x5d`. The [PinePhone touchscreen device-tree change](https://lkml.iu.edu/2007.0/01782.html)
wires its AVDD28 supply to AXP803 LDO_IO0. The one-shot XNU probe first
reads AXP803 REG90/91 over the already working RSB controller. Per the
[X-Powers AXP803 datasheet](https://linux-sunxi.org/images/f/f4/AXP803_Datasheet_V1.0.pdf),
REG90[2:0] must be `011` for GPIO0's low-noise LDO to be on. If that
read fails or the mode differs, it stops before TWI and makes no PMIC
write. It also prints the raw read-only PLL_CPUX register.

If the rail is confirmed, the probe enables only TWI0's CCU clock/reset
bit and PH0/PH1 function 2, then reads GT917S product ID at `0x8140`.
Only an exact `917S` ID permits a second read of configuration byte
`0x804d`. It does not write Goodix configuration, firmware, reset, or
touch status. The original polled transfer has a five-millisecond
deadline for each controller state; it leaves INT_EN clear, honors the
write-one-to-clear INT_FLAG, checks each expected status, and uses SRST
plus bounded LCR clock recovery for a stuck bus. The register layout
and status values come from the [Allwinner A64 user manual, section 7.1](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf);
the [Apache NuttX A64 TWI driver](https://github.com/apache/nuttx/blob/master/arch/arm64/src/a64/a64_twi.c)
was a cross-check. The host controller test covers a complete read and
a timed-out bus with recovery.

QEMU's full Gate 0 build reached the original framebuffer client and
blank state without panic. Its synthetic PMIC did not report the touch
rail, so the TWI probe stopped as designed. The first physical build
panicked because its display image and nine pinned kernel callbacks were
from different builds. After restoring the previous bundle, the staging
tool gained a mandatory callback-word check whenever a display image and
kernel are paired. The corrected 12-minute phone run reached the lock
screen, completed a clean BSD/watchdog reboot to Jumpdrive, left the root
hash unchanged, and produced a data image with a set clean bit and
`fsck_hfs -dfn` exit 0. Its live AXP803 REG90/91 values were `03/1a`;
the GT917S returned product ID `917S` and configuration byte `08` at
`0x804d`. The original Z2 service logged successful start and DMA
bootloading, while the SPI observer saw one generic `transferData` and
one enqueue, with a zeroed 12-byte completion record. That does not yet
prove that this transfer is the bootload command or that completing the
record would wake the driver. The next probe records the generic wrapper's
upper caller and argument layout without reading firmware bytes.

The A64 WDOG0 recovery build arms whole-system reset with its maximum
16-second interval at native button-poller startup and reloads it from
that poller once per second. It stops reloading after the clean restart
hook selects the shortest reset interval. A deliberate QEMU undefined
instruction caused a fatal exception and watchdog reset about 16 seconds
later without QMP. The exact planned phone kernel also reached the
framebuffer client and blank state in the PinePhone QEMU machine; a
minimal, [polled LRADC model](../integrations/qemu-ios/patches/0054-pinephone-model-polled-A64-LRADC.patch)
was needed because this kernel reads the real A64 button ADC page even
under QEMU. On the phone, a three-minute
smoke run armed WDOG0, reached the client, then cleanly returned to
Jumpdrive on the UART reboot token. Its post-run 512 MiB data copy had
clean attributes `0x80000100`, `fsck_hfs -dfn` exit 0, and the same root
SHA-256. These results validate clean restart and QEMU panic recovery;
they do not yet demonstrate a physical panic recovery. Exact boot-file
rollbacks and full data copies are retained under ignored
`work/native-touch-gate0-20260929-001/`.

## Synchronous Z2 ACK seam

A later bounded phone probe hooked the `0xc015b970` wrapper as well as the
generic transfer core. It reached the original framebuffer client and
cleanly rebooted after 120 seconds; the data clean bit remained set,
`fsck_hfs -dfn` exited 0, and the root hash was unchanged. The upper
caller was `0xc044b05c` inside the original Z2 driver. It passed a
16-byte transmit stack buffer, a 16-byte receive stack buffer, and a
null `AppleARMSPICompletion` pointer. A saved kernel-task thread stack
shows that same caller blocked in the SPI controller's synchronous wait.
The first call is therefore an ACK poll, not an asynchronous bootload
request with a 12-byte success callback. Filling such a callback would
target a null record. Static disassembly of the pinned Z2 call site
shows command `1a a1` followed by seven `18 e1` filler pairs. The
qemu-ios iPod model is only a GPL protocol reference for its `4b c1`
ACK and filler responses; the native [bounded responder](../platform/native/pinephone-xnu-input/z2_spi.c)
is an original implementation with an exact-vector host test. It
recognizes only this call-site transaction and reports a follow-up
caller and lengths before adding any further behavior. The current
QEMU tree does not issue a Z2 SPI transfer, so a QEMU boot check cannot
validate the live protocol response; that needs a bounded phone run.

The first bounded responder run answered one ACK poll from `0xc044b05c`.
The next matching `1a a1` poll came from `0xc044b89c`, so the responder now
allows only these two verified callers. In the second phone run, it answered
four ACK polls before the original driver submitted one 49,128-byte SPI
transfer with no receive buffer. This is progress through the original Z2
bootload state machine, not yet a ready multitouch HID client. No firmware
payload was logged, copied, or committed. The next observation must identify
the upper caller and completion contract of that large transfer before it is
handled. The Goodix rail, `917S` ID, and configuration byte `08` remained
correct on this run.

The first responder run exposed a recovery flaw: BSD shutdown could stall
while the button poller continued reloading WDOG0. The poller now reads the
pinned timed-reboot status word and stops reloading once the kernel thread
enters BSD `boot(RB_BOOT)`. A deliberate QEMU shutdown stall reset through
WDOG0 after about 16 seconds. On the second phone run, the UART reboot
command entered BSD shutdown at about 92 seconds and Jumpdrive returned at
108.6 seconds without a manual reset. The post-run 512 MiB data image had
`fsck_hfs -dfn` exit 0 and an unchanged root hash, but its clean-unmount bit
was clear: watchdog recovery happened before clean unmount finished. The
backed-up image was repaired offline with `fsck_hfs -fy`; it changed only HFS
volume-header sector 2 (the clean bit and last-mounted version). That exact
sector was written back through Jumpdrive and verified by full data and root
hashes before another boot. A watchdog reset is unattended recovery, not a
substitute for checking and repairing the data volume.

Two unattended QEMU boots of the exact second-run bundle reset before the
framebuffer client. A temporary watchdog-model diagnostic measured a
16,014 ms gap since the last reload during the root/data mount and launchd
burst, just beyond the old 16-second timeout. The button thread call was
starved, not the watchdog model. The replacement reloads WDOG0 directly in
the existing PPI30 clock interrupt, checks the pinned BSD reboot state before
every reload, and uses a five-second normal timeout. It also hooks the pinned
4A102 `_panic` entry to request the shortest reset. Three independent QEMU
boots of the exact phone kernel/timer reached the framebuffer client and
normal blank without an early reset. Calling the original `_panic` in a
QEMU-only build entered its debugger and reset the machine 0.50 seconds
later. QEMU still does not issue the live Z2 SPI transaction, so a separate
QEMU-only synthetic unknown-transfer probe exercised the 100 ms error return,
then used the guest UART clean-reboot path; its data clean bit stayed set.

The first physical bounded-error run accepted one raw 49,128-byte bootload
transfer, then exposed the next two-byte `0x1a`/`0xa1` ATN_ACK call at
`0xc044b988` with a two-byte receive buffer. Inspection of the pinned
original driver shows that its firmware-send routine submits the same raw
transfer five times, regardless of the transfer status. Our one-shot gate
incorrectly rejected copies two through five, causing repeated driver
initialization. The reboot token reached the clean-reboot thread but the
UART did not show `MACH Reboot` before Jumpdrive returned. Jumpdrive USB
re-enumeration automounted the host's HFS data partition. The first full
copy, taken while that mount was active, showed a dirty header and fsck exit
0; the dirty bit cannot be attributed to XNU. I also mistakenly applied the
offline fsck's one-sector header repair while the host mount was active.
After unmounting both exported HFS partitions, a fresh full copy was clean
(`0x80000100`), fsck exited 0, and the root hash was unchanged. The host
unmount may itself have set the clean bit, so this run does not establish
that XNU completed a clean shutdown. The bridge now
accepts every metadata-identical raw submission, answers the measured
two-byte ATN_ACK with `4b c1`, and bounds the next unrecognized command.

The next physical probe accepted all five 49,128-byte raw submissions and
answered each two-byte ATN_ACK. The first unhandled transfer had transmit
length 272, no receive buffer, and generic core caller `0xc015b93b`. The
initial observer mistakenly logged its leading byte (`0xd4`) as a command
ID; a transfer of this length may carry firmware data, so the ID is not
established and the observer no longer reads or logs that byte. The bridge
returned `kIOReturnUnsupported` after its bounded 100 ms wait; the driver
retried it and later issued a separately identified 16-byte `0xe3`
report-info wrapper call. No firmware payload was retained. The
AppleMultitouchZ2SPI stop/detach callbacks completed,
and BSD reached `MACH Reboot`, but the physical phone kept issuing timer
heartbeats for more than 200 seconds instead of resetting. This is a failed
physical watchdog gate even though the exact five-second register value
(`WDOG_MODE=0x51`, whole-system `WDOG_CFG=1`) matches the A64 manual and a
QEMU-only forced reboot-state-2 test reset in 5.03 seconds. A deliberate
manual restart returned to Jumpdrive. Before USB host attachment, a full
512 MiB UART copy had the **same SHA-256 as the clean pre-run data backup**,
the clean bit set (`0x80000100`), `fsck_hfs -dfn` exit 0, and the unchanged
root hash. The data volume was therefore not damaged in this short run,
but the clean reboot and unattended recovery acceptance checks failed.

The earlier 16-second hardware setting did return the phone to Jumpdrive
after a stalled shutdown, so the next isolated recovery trial restores that
known physical interval while retaining interrupt-context petting and the
reboot-state stop. This intentionally does not claim the requested 4–5 s
physical recovery. The A64 mode table is documented in the [A64 user
manual](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf),
section 3.6.5.17; the discrepancy is experimental evidence, not a new
register definition. The next physical trials below tested a separate
restart request through resident EL2 while retaining this watchdog as a
fallback.

For the 16-second recovery candidate, three independent snapshot QEMU
boots reached the framebuffer client and normal blank with no early reset.
A solo deliberate-panic run wrote `WDOG_MODE=1` (confirmed by QMP read) and
reset in 0.50 seconds. The QEMU-only synthetic unknown-transfer probe
reached a clean `MACH Reboot` and data clean bit on its second run; its
first run stalled during IOKit teardown and WDOG reset with a dirty data
header. That variability is a remaining shutdown limitation, not a clean
three-for-three gate. The phone trial should remain short and retain its
pre-run data backup; the 16-second watchdog is a recovery fallback, not
proof of clean unmount.

## DATA, report info, and restart

The pinned original driver itself names the 272-byte submissions as DATA
packets: on the prior build it logged `0xE00002C7 sending DATA packet`
and retried bootloading 16 times. The bridge now accepts metadata-matched
272-byte transmit-only submissions from the Z2 nub, discards their firmware
bytes without reading or recording them, and returns synchronous success.
It similarly accepts the 49,128-byte raw transfer. The first phone run
with these changes reached `deviceGetReportInfo()` (`0xe3`) but still
returned `kIOReturnUnsupported` on its second transfer. Ghidra analysis of
the pinned driver at `0xc044c174` showed two successive calls to the same
SPI method: their return sites are `0xc044c294` and `0xc044c31c`. The
bridge initially recognized only the first. Both verified sites now use
the same original report-info responder, which checks the request and
generates a 16-byte answer with a length and additive checksum.

On the second bounded phone run, both `0xe3` transfers were answered, the
repeated report-info errors disappeared, and `AppleMultitouchZ2SPI::start`
completed in 1,373 ms after reporting that it enabled power and scheduled
bootloading. The prior run retried for about 16 seconds and terminated the
driver. This is progress through driver startup; the log does **not** yet
show a registered multitouch HID client or a touch frame. Earlier 8-byte
calls at `0xc044bbc0` (MemRead) and `0xc044ba8c` (long ATN_ACK), and a
16-byte register-write call at `0xc044bd14`, still receive bounded
unsupported results. The driver printed a register-write ACK error before
continuing. They are the next protocol operations to analyze one at a
time. All bridge logs contain only command IDs, lengths, callers, and
counts, never firmware payload bytes.

The old restart continuation at `0xc06d87ae` is a `wfi` branch loop after
WDOG0 setup; it does not repeatedly write the restart key. A direct
AArch32 `smc` candidate undefined-instruction faulted in QEMU and was
never staged on the phone. The staged path instead issues a private
AArch32 `hvc` after storage drain. A hash-pinned, 108-byte addition in the
resident initializer’s lower-AArch32 EL2 vector validates that request
and invokes TF-A `PSCI SYSTEM_RESET` (`0x84000009`) by AArch64 `smc`.
Both EL2 and XNU retain an explicit WDOG0 restart-key fallback. In both
bounded physical runs `MACH Reboot` was followed by a fresh TF-A/U-Boot
boot and Jumpdrive without manual reset. The UART did not timestamp the
instant of reset or distinguish PSCI from the immediate watchdog fallback,
so the exact reset mechanism remains unproven. It did establish that the
previous indefinite WFI hang is gone.

The first physical trial’s post-run 512 MiB data copy matched its pre-run
SHA-256 exactly. The second copy changed during normal guest activity,
but both copies had the clean bit set and `fsck_hfs -dfn` exit 0; the root
SHA-256 remained
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
No queue-full, failed block-request, or panic line appeared. The QEMU
smoke for the second bundle reached the framebuffer client and rebooted
cleanly on its second attempt; its first attempt reset during the known
early watchdog-starvation timing window. The stage tool checked the
initializer vector words and retained byte-exact AHVBOOT rollbacks for
every changed boot file.

An unchanged-bundle 120-second phone observation confirmed the Z2 service
stayed registered and `AppleMultitouchSPIUserClient` attached, but no touch
frames appeared and the user client repeatedly detached and reattached.
Ghidra identified the blocking register-write helper at `0xc044bc24`:
after its 16-byte `1e 33` control packet, it requires the distinct
two-byte `4a d1` acknowledgment. The native bridge now recognizes only
that pinned write call and answers its next two-byte ATN_ACK with `4a d1`.
On the next bounded phone run, all four calibration register writes in
each attempt received this ACK, and the prior write-error line disappeared.
The driver then issued a new, boundedly rejected two-byte request from
`0xc044deac`. Ghidra resolves it to `MTSPIBootloader_Z2::peformZ2CalibSeq()`
sending `1f 01` before a 65 ms wait and a separate acknowledgment. That is
the next isolated control step. The write-trial data volume remained clean
with fsck exit 0 and unchanged root hash; its normal guest writes changed
the data SHA-256 from
`6a51ce4b7bbbbbd7afad306067b6b259921be146f3a822643fd9a69e981525c8`
to
`da021a81a1adde48acc9bcb5813d350ce05c46d63193dafe773891caf4ad5b14`.

The next isolated responder accepts only the pinned `1f 01` calibration
request from `0xc044deac`, after the four verified register writes. The
original driver checks transfer success, waits 65 ms, and requests an
acknowledgment separately. The bounded physical run logged accepted
calibration requests and advanced to a 12-byte transaction at `0xc044e89c`
and 16-byte transactions at `0xc044bed4`; unknown operations still failed
promptly. Ghidra identifies them as the HBPP `1d 53` EXEC packet and the
two-stage `e2` device-info query. The data image remained byte-identical
to its clean pre-run backup at SHA-256
`da021a81a1adde48acc9bcb5813d350ce05c46d63193dafe773891caf4ad5b14`,
`fsck_hfs -dfn` exited 0, and the root hash was unchanged. Battery read
31% and Charging in Jumpdrive after the run.

The native input slot was subsequently expanded to the checked
`0xc06d9400..0xc06e0000` region; the build asserts its link end and
rejects overlap. Host tests and an exact phone-kernel QEMU smoke passed
the combined short-report bundle. Its first physical run accepted one
raw bootload and one DATA packet, then answered `e2`, `e3`, and both
stages of `e6` for `d1`, `d3`, `d0`, and `a1`. Ghidra and the phone trace
exposed a mistake in the MemRead recognizer: the second byte is `0x73`,
not `0x79`, so that one eight-byte request received a bounded error.
This did not prevent the driver from proceeding to those report reads.
The clean reboot token returned the phone to Jumpdrive without a panic.
The corrected MemRead recognizer passed a second phone run. The first
firmware download and `d1/d3/d0/a1` short reports again completed.
At about 48 seconds, userland repeatedly opened and closed
`AppleMultitouchSPIUserClient`; the driver made 15 additional bootload
attempts, then called its small interrupt-result read at `0xc0445190`
and short-control write at `0xc044d27c`. Those were boundedly rejected
by that build. The guest returned cleanly to Jumpdrive; the post-run
full data copy again had a set clean bit and fsck exit 0, with root
unchanged. The next build accepted both pinned calls in a 95-second
phone observation: one small result read, an `e4` short-control write
for report `0x70`, and its following `e1` status. It made no further
unsupported Z2 transfer and returned to Jumpdrive on the clean reboot
token without a panic, queue overflow, or failed block request. The
post-run 512 MiB UART copy retained the clean bit, passed
`fsck_hfs -dfn` with exit 0, and left the root SHA-256 unchanged.
Jumpdrive reported 28% battery and Charging afterward. The
user client still detached and reattached, and the driver made 15
repeat bootload attempts after the first successful one. No `0xea`
frame read or delivered touch was observed. The next gate is to capture
and signal the original driver's `IOInterruptEventSource` only when a
verified Goodix frame is pending, then inspect its actual frame-read
commands before supplying a `0x44` path packet.

### Session reset and frame bridge (2026-09-30)

The first run after `e92f018` revealed a second user-client-triggered
bootload. Resetting the responder's `running` phase on each accepted raw
download let that cycle proceed through DATA, calibration, register writes,
EXEC, and device info. Its next `e3` request was report ID `bf`, with a
valid `0x01a2` request checksum. A separate bounded build offered a
conservative one-byte zero-valued `bf` report. The following phone run made
no unsupported Z2 transfer, kept the original framebuffer client, and
returned through BSD reboot to Jumpdrive. This establishes transport
progress; the semantic meaning of `bf` remains unverified. Each run used
exact staged hashes and a rollback copy. Both post-run 512 MiB data copies
had the clean bit set, `fsck_hfs -dfn` exit 0, and the unchanged root hash
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.

The phone's full GT917S config read at `0x8050..0x813e` had version `47`,
720×1440 maxima, ten contacts, `0x8056=0d` (X2Y bit set), and matching
stored/calculated checksum `0x3469`. The earlier `0x804d` sample is outside
GT917S configuration and cannot determine orientation. The Z2 setup hook
measured driver `c0578000`, interrupt source `c057acc0`, matching owner
pointer, and a firmware flag of zero at the early sample. The bridge now
checks those pointers and the live firmware flag before signaling the
original `IOInterruptEventSource` from its 40 ms poller. It reads Goodix
status and contacts through bounded TWI0 transactions and only writes zero
to `0x814e` after a complete contact report. A pure event tracker encodes
down/move/release/full-end into the original `0x44` format. The `0xea`/`0xeb`
length and data replies use the original driver's checksum rules. These frame functions passed focused
host tests and a freestanding cross-build. Contact delivery remains a
candidate until the QEMU interrupt/frame gate and a physical slide pass.

The standard QEMU headless tree disables `spi2`, so a synthetic-contact
injection there did not start the Z2 driver or exercise frame reads. A
QEMU-only tree variant enabling `spi2` hit an early kernel null abort at
`c012ef36`, before touch startup. Thus the interrupt/`0xea` path has passed
host tests and the freestanding build, but has not passed a native QEMU or
phone delivery test. It remains behind the explicit touch-delivery build
flag; the `bf` phone bundle remains the last known-good Z2 session bundle.

The bounded frame-delivery phone trial on 2026-09-30 reached the framebuffer
client at 37 s and cleanly rebooted through PSCI after the UART token at
180 s. Three Z2 bootload cycles completed without unsupported transfers.
No ATN signal or frame read appeared, so no physical
touch delivery was established. The early source sample still showed the
driver firmware byte at offset `0x69` as zero; the delivery poller's live
gate state needs measurement before treating that byte as a ready flag.
The 512 MiB post-run data copy had the clean bit set, `fsck_hfs -dfn` exit
0, and the root hash unchanged. The touch log prefix counters
were present in the trial build, but never reached in this run.

A follow-up 90 s read-only gate probe showed `run=1`, source owner equal to
the driver, live state word `0x00000101`, TWI0 available, and successful
GT917S `0x814e` reads. All six ten-second samples reported contact status
`00`, zero queued/read frames, and zero down/up events. It returned through
the clean reboot token without a panic or failed storage request. This
eliminates the responder-ready and source-ownership gates as the observed
blocker; a physical contact was not observed by the Goodix status read in
that window. A user-confirmed swipe during a live capture is needed before
attributing that to the controller rather than the absence of input.
The second run's full data copy also had a clean bit, `fsck_hfs -dfn` exit
0, and unchanged root hash. After those checks, the staging tool archived
25 older AHVBOOT rollback folders with verified file hashes into host
`work/` directories. Two folders pruned during staging before the archival
tool existed were reconstructed from exact local build outputs; all six
files matched their recorded pre-deletion hashes. AHVBOOT now retains the
current trial rollback and the last known-good Z2 `bf` rollback, with
about 93 MiB free.

The next interactive phone run observed a user swipe through GT917S
(`x=138` to `418`, `y≈1126`), encoded `0x44` frames, and signals on the
original Z2 interrupt source. The first driver transfer reached
`0xc044b384` with 16 bytes each way but the responder rejected it; no
frame was read. Ghidra places `0xc044b384` in `FUN_c044b2dc`, explicitly
labelled “Reading result length”: it sends `0xea` or `0xeb` (from driver
offset `0x7d5`), subcommand `0`, and a 16-bit sum over the first 14
request bytes. It reads the result length at reply offset 1 after checking
the corresponding reply sum. `FUN_c044b4b8` then sends subcommand `1`
and validates the packet header and payload checksum before passing the
`0x44` body to the driver's frame consumer. The bridge now accepts either
`0xea` or `0xeb` in those two stages and logs their first few completions.
The proposed `0x47` Z2 clear was removed because neither this Z2 call
path nor the physical trace established it; an actual unexpected transfer
will still fail fast and report its caller.

The display service doubles a 320×480 source and centers it on the
720×1440 panel, giving offsets `(40,240)`. The existing Goodix mapper
uses the exact inverse: reject positions outside `[40,680)×[240,1200)`,
subtract the offsets, then divide by two. The GT917S configuration has
the X2Y bit set and reports 720×1440 output extents; the physical
horizontal swipe increased reported X at nearly constant Y, so no extra
software swap is appropriate. A host regression now checks that the
measured swipe positions map to guest X 49→189, Y 443, then into the
corresponding 4602×7306 Z2 sensor units. The interactive run returned
cleanly to Jumpdrive. Its post-run 512 MiB copy had SHA-256
`d79e08522516efd8f6a30f1b98c788750eff7887af0b91e94e0fc17b8ea2c316`,
the clean bit set, `fsck_hfs -dfn` exit 0, and the unchanged root hash
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
The revised frame responder has host checks but awaits a bounded phone
swipe to confirm the packet reaches SpringBoard.

That bounded swipe reached both `0xeb` stages: UART recorded 18 queued
Goodix frames and nine completed Z2 packet reads. The other nine
`c044b384` length calls failed because the responder required counter byte
`1`. Ghidra `FUN_c044ad54` shows the 4A102 driver toggles offset `0x7d6`
between `1` and `2` after a successful frame; the upstream Linux driver
uses the same alternating counter. The bridge now accepts both values
with the existing request checksum checks. The user saw no slider motion
in the partial-delivery run, so SpringBoard touch acceptance remains to
be tested. The phone rebooted cleanly; the next 512 MiB copy had SHA-256
`eaea320acba90c2ae2931ced3bf8aad9cc28e1f47b2e386c76222273f26cf1a6`,
clean bit set, `fsck_hfs -dfn` exit 0, and root hash unchanged. The
verified AHVBOOT rollback archive retained the current and last-known-good
sets and copied the older folder to host storage before removal.

### Frame dispatch and surface orientation (2026-09-30)

With the alternating `0xea`/`0xeb` frame counter accepted, the next
physical swipe produced 152 queued and 152 read packets, 14 down and 14 up
events, and no SPI or block errors. The slider did not move. The previous
`mt=0 enqueue=0` heartbeat was misleading: its `enqueue` hook observes
`AppleARMSPIController::enqueueSPICommandGated` at `0xc015b32e`, not the
user-client `IODataQueue`. Ghidra of the pinned 4A102 kernel places the
actual packet path at `0xc044b4b8` (header and payload checks), virtual
`+0x40c` to `0xc044546c` (type dispatch), virtual `+0x3bc` to
`0xc0442e80` (enabled-client table), then `0xc04476d4` (queue enqueue).
The diagnostic build pinned its three observer pointers at `0xc0451cb0`,
`0xc04522b0`, and `0xc0442f34` against the original words before staging.

An untouched two-minute phone boot showed one registered client with flags
`0x05` (frame bit enabled) and a non-null queue after the early setup calls.
The first three short-lived user clients made selectors 3, 4, and 0; the
fourth stayed attached. Selector 3 was followed by bootloading, including
in the untouched run, so the later bootloads cannot be attributed to
swiping. A diagnostic-only tap after the stable client attach generated
three `0x44` packets (down, up, full end). All three passed the driver's
frame checks and reached `c04476d4` with one enabled client, a non-null
queue, and return 0. This proves queue delivery; the slider failure is
downstream of that point. Both boots ended in clean PSCI reboot. Their
full data-volume copies passed `fsck_hfs -dfn` with exit 0, had the clean
bit set, and left the root hash unchanged. The rollback archive retained
the current and last known-good sets.

Review of the pinned GPL qemu-ios reference found that its LCD input path
inverts Y before filling the Z2 path packet (`fy = 1 - y/2^15`) and its
first path ID is 1. Our bridge had sent top-origin Y and Goodix ID
unchanged, so a touch near the lock-screen slider was interpreted near the
top of the display. The original MIT implementation now maps
`(guest_x, guest_y)` to `(guest_x*4602/319,
(479-guest_y)*7306/479)` and sends `path_id = goodix_id + 1`.
The host vector for panel `(144,1094)` is guest `(52,427)`, sensor
`(750,793)`, path ID 1. Host packet tests pass. The corrected build then
completed one 180-second phone boot with the client enabled, no panic or
storage error, and a clean reboot, but no physical contact occurred in that
window. Its data copy again had a clean bit, fsck exit 0, and unchanged
root hash. A later user-observed swipe reached the active client and made
the slider respond as though held, but it did not follow movement. That
run delivered 381 queued and read frames and ended with a clean data-volume
bit, fsck exit 0, and unchanged root hash.

### Physical drag and unlock (2026-09-30)

The pinned `MultitouchSupport` contact parser reads signed X/Y velocity
fields from each `0x44` path contact. Our bridge had left both at zero on
every MOVE event. The bridge now computes each component from successive
mapped sensor positions and frame timestamps, preserving the earlier Y
inversion and nonzero path ID. A host regression checks signed velocity on
MOVE and zero velocity on END. The physical build changed only the timer
module; the kernel hash remained pinned. During a bounded phone run, real
GT917S contacts became Z2 frames and the original driver enqueued them to
an enabled user client with result zero. The user confirmed the slider
tracked a swipe, unlocked the phone, and accepted touch input in Settings.
The run requested a clean reboot at 180 seconds and returned to Jumpdrive
through PSCI at about 200 seconds, with zero storage queue errors and no
panic. The 512 MiB post-run data copy has SHA-256
`20dea5b61c00f4821d2bb17c9cbb2f65517d8364b1fb09d700c0770b80ac211b`,
its clean bit is set, and `fsck_hfs -dfn` exits 0. The root SHA-256 remains
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
The user changed Auto-Lock to Never in Settings during the same run; that
preference has not yet been independently read back after reboot. UART,
staging hashes, and the full data copy are retained under
`work/native-touch-gate0-20260929-001/`.

### Monotonic timing and longer interaction (2026-09-30)

The original `clock_get_uptime` binding returns absolute counter ticks.
Touch frames now convert that 64-bit count at the pinned 24 MHz timebase
to monotonic milliseconds, rather than using `poll_count * 40`. Host tests
cover long uptimes, millisecond wrap and measured 60/70 ms intervals in the
velocity calculation. A short UART line records each submitted frame's
timestamp, contact count and active ID mask. The exact phone kernel passed
a QEMU framebuffer/clean-reboot smoke test; all 29 CTests, 438 Python tests
and the repository audit passed.

The physical interactive window lasted about 12 minutes after client attach.
The user reported that the tests performed worked, but could not establish
visible pinch-to-zoom. UART recorded 1,476 submitted frames: 488 contained
two contact records and 470 had two simultaneously active IDs. The median
interval within contact sequences was 46 ms; delays ranged from 45 to 247 ms
when intervals of 250 ms or more were excluded. This proves two-contact
delivery and real timing, not visual acceptance of a pinch gesture.
The saved SpringBoard preferences retain `SBAutoLockTime = -1` and
`SBAutoDimTime = -1` before and after the run.

The clean UART reboot was requested at 780 seconds and Jumpdrive returned
at about 800 seconds, with no panic, full queue or failed-request marker.
The post-run 512 MiB data copy has SHA-256
`5232beedca22b3211dc847011e3926fea974addbad9889086557104ce918d47a`,
the clean bit set and `fsck_hfs -dfn` exit 0. The root hash is unchanged.
Jumpdrive reported 37% battery before and after, charging on laptop USB.


## Allocated bootload descriptor, 30 September 2026

The offline-photo trial exposed a touch regression in the battery candidate.
The original HBPP download passed an `IOBufferMemoryDescriptor` at
`c057c800`, while the responder incorrectly required the address
`c057d980` observed in an earlier heap layout. It rejected the same
49,128-byte synchronous transfer, leaving the driver in bootloader state;
the run submitted zero touch frames. The Camera Roll files did not change
the kernel or input module.

Ghidra inspection of the original `FUN_c044e114` confirms that it allocates
an `IOBufferMemoryDescriptor` for each download and passes that object to
the original SPI transfer method. The responder now accepts an aligned
kernel descriptor address while retaining the exact immediate caller, Z2
upper-caller range, transfer length, zero receive pointer and null completion
checks. Neither the descriptor nor firmware payload is read. Host tests
cover both observed heap addresses and reject null, userspace, unaligned
and out-of-range addresses.

Trial 13 returned through `MACH Reboot` to Jumpdrive. A full 512 MiB data
copy passed read-only fsck with the clean bit set; the root hash remained
unchanged. The corrected candidate completed an approximately 11-minute phone trial:
HBPP transfer acceptance and running state appeared at 8 seconds, the UI
client enabled at 55.6 seconds, and the UART request returned through
`MACH Reboot` at 654.4 seconds to Jumpdrive at 669.9 seconds. No physical
touches were recorded while the interaction prompt remained unanswered;
this validates controller startup, not unlock or pinch behavior. The full
post-run data copy again passed fsck with a clean bit and unchanged root.
The candidate also passed a QEMU boot/clean-reboot gate. Host verification
passed 30 CTests and 443 Python tests.

The repeated trial kept the same corrected kernel. The user confirmed that
unlock and touch worked. UART recorded 824 frames, including 17 two-contact
frames. Photos remained empty despite Settings counting the DCIM image;
this is the N45 album-capability limitation described in chapter 87, so
visible pinch zoom was unconfirmed at this earlier checkpoint. The UART clean-reboot request at
950.2 seconds reached `MACH Reboot` at 959.6 seconds and Jumpdrive at
970.1 seconds. The first post-run UART copy failed strict transfer validation;
its bytes were retained and a fresh read was requested.

The fresh post-run read succeeded: all 512 MiB match the phone SHA-256
`3d28c351c8f14023552b1f984dd1e78d80b58b89e9f6281b133336f982671789`.
The clean bit is set, full read-only fsck exits 0, and the root hash remains
unchanged. The failed transfer is retained separately and was not used.

## Distinct finger identities

Physical trial 16 delivered two active Goodix contacts while Photos displayed
the synced grid, but the user reported no pinch zoom. The original
`MultitouchSupport` parser copies contact byte 2 to the finger identity field.
Ghidra inspection of `MultitouchHID` at `_mthmlite_ProcessHandState` and
`_mthm_CreateDigitizerPathChildEvents` shows that the hand's child-event table
is indexed by recognized finger identities 1..5. Reusing identity 2 for every
path overwrites that table slot, despite the two-contact packet count.

The bridge now allocates distinct identities in the order 2,3,4,5,1 and keeps
each identity stable across movement and contact ordering changes. Release
retains the old identity; the slot becomes available in the following frame.
Additional contacts are unclassified (identity zero) until a slot becomes
available. The original consumer recognizes at most five UI finger identities.
The serializer rejects duplicate active nonzero identities. Host controls
exercise simultaneous contacts, reordered movement, partial release and slot
reuse, alongside malformed duplicate labels. Host tests alone do not
establish visible pinch; the physical acceptance below supplies that evidence.

The QEMU variant enabling SPI2 repeated its previously recorded null abort at
`c012ef36` before touch startup. The headless tree disables that service, so
its clean boot can verify the combined build but cannot validate Z2 contact
consumption. These failed probes remain under
`work/native-brightness-20260930-001/qemu12-twofinger-baseline/` and
`qemu13-twofinger-fixed/`. They do not validate contact consumption;
physical trial 18 below supplies the visible pinch result.

Physical trial 18 used the finger-identity revision alongside the brightness
minimum adjustment. The user confirmed that spreading two fingers enlarged
the grid in Photos. Before clean shutdown, UART recorded 439 submitted
frames including 123 with two active contacts. This is visible pinch
acceptance, beyond packet-count evidence. All 30 CTests and 447 Python tests
pass; the private input image fits at 27,272 of 27,648 bytes. The combined
headless QEMU build also completed a clean reboot. The full 512 MiB post-run data copy matched the UART SHA-256
`da79d8ea036df8039e45c28400d5cf82dc3c77de1ac19fbff1f857aac0b85ff7`,
retained the clean data bit and passed fsck. The root hash remained unchanged.
The automatic extraction recovered six screenshots (four from trial 16 and
two new captures). Evidence is under
`work/native-touch-gate0-20260929-001/post-fingers-brightness-run18/`.
