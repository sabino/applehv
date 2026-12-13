# Original A64 PHY0 peripheral lease, 7 October 2026

Offline implementation for AHV-036. `phy_lease.c/.h` have no hardware adapter,
controller publication or device access. Root owns integration and physical
acceptance. The standalone fixture and ARM build pass; this is not evidence of
USB enumeration.

## Primary register evidence

[Linux v6.12 PHY driver](https://github.com/torvalds/linux/blob/v6.12/drivers/phy/allwinner/phy-sun4i-usb.c)
defines the A64 configuration, including PMU SIDDQ clearing, dedicated PHY
clocks and dual routing. It supplies the numeric control fields below.
[Its A64 device tree](https://github.com/torvalds/linux/blob/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi)
supplies the physical bases. No upstream implementation is copied into this
original lease.

| Logical register | Physical address | Fields admitted by this lease |
| --- | --- | --- |
| ISCR | `0x01c19400` | Pullups 16/17, force ID 14..15 and force VBUS 12..13 |
| PHY route | `0x01c19420` | Bit 0 selects MUSB |
| PMU0 HCI PHY control | `0x01c1a810` | Clear bit 1, A64 SIDDQ |

**PMU0 + `0x10` is not PHYCTL + `0x10`.** The observed PHYCTL word at
`0x01c19410 = 2` is the serial PHY access port, which this lease never writes.
The reported physical clock probe captured ISCR `0x40000000` and route `1`;
it did not observe PMU0 control. The fixture tests both possible SIDDQ states
without labelling either a physical measurement.

[U-Boot v2023.07 MUSB definitions](https://github.com/u-boot/u-boot/blob/v2023.07/drivers/usb/musb-new/sunxi.c)
name ISCR status bits 30..24 and change flags 6..4. Its control helpers zero
the change flags before every write. This lease also writes zero to those
flags, and to the named status fields. It does not acknowledge an event while
changing device controls. The fixture models pending flags as W1C and asserts
zero writes to all non-control status/flag bits.

The inspected [vendor A64 manual v1.0](https://files.pine64.org/doc/datasheet/pine64/Allwinner_A64_User_Manual_V1.0.pdf)
has an OTG overview on page 584, without an ISCR register table. It does not
independently establish ISCR flag semantics; the primary U-Boot implementation
is the masking evidence. That manual's host HCI table must not be mistaken for
the A64 PHY0 PMU + `0x10` definition.

The device tree declares small apertures that do not span the driver's route
or PMU-control accesses. The native adapter must admit Device mappings covering
`0x01c19400..0x01c19423` and `0x01c1a800..0x01c1a813`, then enforce exactly the
three logical addresses. It must not use the declared four-byte PMU span as a
reason to silently substitute PHYCTL.

## Lease contract

The caller excludes other PHY0 owners and holds an independently verified
OTG/PHY0 clock/reset lease. Read/write/barrier and critical-section callbacks
are mandatory. `clock_ready` returns zero only for that live verified lease;
`external_cable` returns a measured boolean, using neither forced ISCR state
nor Linux's no-detector cable-present fallback. Both checks precede admission;
cable truth is checked again immediately before forcing VBUS high. The
controller stays disconnected until acquisition and verification succeed.

Ready inherited fields are adopted without writes. Unforced device fields,
SIDDQ and route are normalized in this order: wake PHY0, select MUSB, enable
pullups/ID-high, force cable VBUS high. Explicit force-low/host and reserved
force encodings refuse admission. No serial tuning or calibration, host VBUS,
PMIC, PHY1, EHCI/OHCI, PLL or CPU-clock programming is included.

Writes preserve unrelated live control fields and use barrier plus masked
readback. Ownership is recorded before an ambiguous write can fail. Cleanup
disconnects/drains the controller first, restores changed fields in reverse
order, and releases the clock lease last. It preserves unrelated later changes
and retains every remaining claim when read, write, barrier or ownership
validation fails. The caller retries cleanup; it must not release clocks or
start another owner while claims remain.

An uncertain whole-word write admits only the original or attempted field
value. A third value refuses restoration rather than overwriting a possible
external owner. If cable disappears, verification returns not-ready, and an
unforced baseline can still be restored. An inherited forced-high baseline is
never reasserted by a control write without fresh measured cable presence;
that failure retains ownership for explicit recovery. Fully adopted fields
remain the loader's state and are not changed during disposal.

## Executed offline checks

From `applehv/`:

```sh
python3 -m unittest -v tests.test_usb_phy_lease
```

The wrapper runs a host UBSan fixture and an A53 ARM freestanding compile,
requiring no undefined imports and all three public entry symbols. The ARM
final lease object has 1,992 text bytes and no data/BSS. Fixtures cover all 16 combinations
of inherited fields; both hypothetical PMU handoffs; sticky status flags;
host/reserved roles; absent/invalid/error cable truth; lost clock readiness;
all callback fault positions in acquisition and cleanup; applied, unapplied
and dropped writes; failed grouped-field readback; and external changes to
owned/adopted fields. Prerequisites remain owned after failed cleanup.

The direct address/UB sanitizer fixture also passed with heap-leak detection
disabled because the host uses ptrace and this code allocates no heap. The
repository wrapper uses UBSan and needs no sanitizer environment exception.
No full suite, production profile, router or hardware run was performed here.

Private retained receipts are under `work/usb-phy0-20261007-001/`:
`primary/provenance.json`, vendor manual/hash receipt, `verification.json`,
host fixtures and `phy_lease.arm.o`. Primary file SHA-256:

| File | SHA-256 |
| --- | --- |
| Linux PHY driver | `6530072023d95bafbbac2bcfc4510cfca4b12c3a96b1e84b75ccd8f3453a0b21` |
| Linux A64 device tree | `cc9bc2654319a3f7038a6b84961989631afe428828db5fed114f929006721725` |
| U-Boot PHY driver | `b1988c5b997452b1ae710f8ea49cfcccf4137640e5aa75f3e9a3432693697a61` |
| U-Boot MUSB definitions | `97e51916500a9e93811e855c5a5b791869d528efab8c0a72c6879f4a32752300` |
| A64 vendor manual | `e380b08cdd1dc1624aa235665110b3db3b5ac44971b29197d24ad881f33ad9ce` |

## Physical gates and limits

The first native adapter run must record actual PMU0 + `0x10` before changing
it, prove clock/mapping admission, provide independently measured external
cable truth, and report all three masked readbacks and exact cleanup. It must
keep the controller disconnected throughout this lease-only gate. Only after
that succeeds should the bounded controller trial connect and report host
`lsusb`/descriptor traffic. Root keeps UART and automatic trial recovery active.

Inherited analog tuning/calibration is deliberately accepted, not measured by
this lease. Device mapping, physical regulator voltage, PHY settling under
both loaders, and real cable detection remain native/hardware acceptance
gates. There is no assertion that these register changes alone enumerate USB.

## Native adapter, still offline

`phy_native.c/.h` now binds this same tested lease to the existing native clock
lease. Its ABI is:

```c
typedef int (*AhvUsbPhyCableRead)(uint8_t *present);
int ahv_usb_phy_native_acquire(AhvUsbMapIO, AhvUsbMapDevice, AhvUsbPhyCableRead);
int ahv_usb_phy_native_verify(void);
int ahv_usb_phy_native_verify_hardware(void);
int ahv_usb_phy_native_cleanup(void);
const AhvUsbPhyNativeReport *ahv_usb_phy_native_report(void);
```

Acquire requires a normal thread with IRQs initially enabled and an already
verified exclusive native clock lease. It admits two separate, aligned Device
pages through the exact existing `io_map`/`map_device` ABI, flags `3`, with
returned-end checks: `0x01c19000` and `0x01c1a000`. Null, unaligned, overflowing,
aliased or incomplete mappings refuse all PHY MMIO. The only accessible words
are first-page offsets `0x400`/`0x420` and second-page offset `0x810`.
The adapter calls **the existing `ahv_usb_clock_native_verify`**, including
before writes and cleanup; it does not substitute a cached clock boolean.

Full `verify` still requires measured cable presence for admission and
connection. The separate read-only `verify_hardware` checks the same active
lease, clock readiness and exact field ownership while omitting only the cable
predicate. It permits a safe physical disconnect/drain after an unplug or
sensor error. It never consumes the cable callback, grants no connection
admission, and still refuses lost clocks, uncertain/inactive state or ownership
takeover. The transport must use full verification before connecting on.

IRQ control is saved/restored around each lease operation. Nested clock
verification preserves an already masked outer caller. The injected cable
callback also runs inside that exclusion: root's read-only RSB callback must
preserve the incoming mask, use the actual thread/context guard and shutdown
state, and not reject merely because CPSR.I is already set. Success zero must
return a measured `0`/`1`; negatives report failure. The adapter contains no
PMIC accesses, controller connect, serial tuning or PHYCTL writes.

The report is ABI version `1`, 76 bytes. It records admitted pages, initial and
latest successful ISCR/route/PMU0 words with validity masks, access counts,
ownership, active state and errors. Its getter performs no MMIO. These words
are sequential observations, not an atomic hardware snapshot. Failed partial
cleanup retains the access capability and callback until all claims have been
restored. The existing XNU `io_map` mappings persist; cleanup revokes this
adapter's access capability, without claiming an unavailable unmap operation.

Executed focused checks:

```sh
python3 -m unittest -v tests.test_usb_phy_native tests.test_usb_phy_lease
```

Four tests pass. The native host UBSan fixture links the actual clock lease
and adapter, models only PHY MMIO/IRQ/cable callbacks, and verifies exact Device
mapping admission, both incoming IRQ masks for verify/cleanup, nested RSB-like
exclusion, no report-getter MMIO, fully inherited adoption, callback failure
positions, applied/unapplied/dropped writes and partial cleanup claims.
Lost clock readiness blocks all additional PHY accesses until restored.
All untouched page words, including MUSB, PHYCTL and host passby, remain
unchanged. An ARM A53 relocatable closure of PHY native/lease, clock native/
lease and the existing read-only observer has zero undefined symbols.
Its 76-byte report is initialized data. Final retained cross-build commands and
objects are in `native-cross2/` and the source/test hashes are in
`verification-native2.json` under the same private
work directory. Root alone integrates this into the exact-build USB module.
The final native adapter object has 1,936 text bytes; the older separate
`verification.json`/`verification-native.json` and `native-cross1/` proofs
remain retained as earlier implementation receipts.

For the first bounded disconnected phone run, print the native report before
cleanup as well as the cleanup result: `initial_valid=7`, actual PMU0 control
and its masked SIDDQ readback, route/pullup/ID/VBUS fields, independent cable
truth and the remaining ownership masks. Record clock admission and both
Device mappings. After disconnect/drain and successful PHY cleanup, verify
the initial owned controls are restored and then release the clock lease.
No physical adapter run or `lsusb` acceptance has occurred in this task.

The final fixtures specifically prove hardware-only verification succeeds
with absent/error cable truth while full admission rejects it, preserves both
incoming IRQ masks and does not invoke the cable callback. They also prove
lost clocks and field takeover block this physical-off readiness predicate.
