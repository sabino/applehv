# 7E18 MUSB peripheral bring-up boundary

Preparation on 5 October 2026. The existing unpublished lifecycle
probe passes two allocation/deletion cycles. The real hardware preflight maps
the CCU correctly and observes bus/reset `00004742`, PHY clock/reset zero;
it therefore avoids controller access while gated. This does not prove USB
enumeration or stock Mux publication.

## Hardware identity

The [pinned A64 device tree](https://raw.githubusercontent.com/torvalds/linux/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi)
identifies MUSB at `01c19000`, PHY0 at `01c19400`, its separate PMU0 resource
at `01c1a800`, and SPI 71 (GIC ID 103). MUSB uses the A33-compatible controller
description. PHY1 and EHCI/OHCI remain separate resources.

The [pinned controller description](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/sunxi.c)
requires the bus clock and reset, selects PIO through the vendor register,
and gives this compatible five nonzero endpoint numbers. This compatible
does not request the older A10 SRAM-D ownership step. It has no readable
CONFIGDATA register; a fabricated capability read is not acceptable. EP0
FADDR is indexed and must be zeroed after selecting endpoint zero on reset.
Status latches require explicit acknowledgement. Register offsets and widths
must follow the sunxi layout, not a generic MUSB memory map.

The [pinned A64 PHY description](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/phy/allwinner/phy-sun4i-usb.c)
routes PHY0 to MUSB through bit 0 at PHY base `+20`; clearing it selects the
host controllers. ID/VBUS forcing lives in ISCR, with two-bit fields at
14 and 12. A64 has a separate PHY clock/reset and PMU SIDDQ handling; its
analog serial-control port is at `+10`. Calibration/tuning is a separate
operation from enabling clocks. These are numeric register facts, not a
license to copy the Linux implementation or assert that defaults work.

## Original bounded clock lease

The original [clock lease](../../platform/native/pinephone-xnu-usb/clock_lease.c)
now cross-builds with the unpublished USB object. Numeric CCU fields come from
the [pinned A64 CCU description](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/clk/sunxi-ng/ccu-sun50i-a64.c):

| Step | CCU offset | Owned field |
| --- | ---: | --- |
| Bus clock | `60` | OTG gate bit 23 |
| PHY clock | `cc` | PHY0 gate bit 8 |
| PHY reset release | `cc` | PHY0 reset bit 0 |
| Controller reset release | `2c0` | OTG reset bit 23 |

Snapshot the three words before mutation and reject any already-enabled owned
field, EHCI0/OHCI0 gate/reset, or OHCI0 PHY clock. Each RMW uses the latest
serialized register value and touches only its field. Claim before an
ambiguous write and require actual readback. Dispose walks the dependency
order backwards; a failure retains that field and all prerequisite clocks.
Confirmed fields changed behind the lease reject as conflicts. Unknown outcomes
retain explicit ownership until the caller retries restoration. This is not a
substitute for an exclusive peripheral owner: another writer setting the same
bit to the same value cannot be discovered by register comparison.

The caller must supply verified Device-map read/write operations, the native
IRQ save/restore boundary and exclusive OTG/PHY0 ownership serialized with
other CCU writers. Those operations are not yet bound or invoked on the phone.
The object has no boot hook, mapping, controller access or service publication.
The direct C fixture checks two cycles, all 15 occupied-field combinations,
five host conflicts, every modeled acquisition/cleanup read failure, ambiguous
applied/unapplied writes, failed readbacks, prerequisite retention, retry and
preserved unrelated MMC/PHY1 fields. Verification read failures prohibit
controller admission without mutating the lease. A failed cleanup makes
verification return not-ready even if the remaining clock fields still match.

Keep CPU clock, PMIC/VBUS drive, PHY1, EHCI/OHCI, storage and Apple userland
unchanged. Before a controller interrupt
is enabled, the indexed window, finite FIFO layout, W1C handling and admission
state must already be owned by the same workloop/gate.

First hardware acceptance: two real lease/observe/restore cycles, with the
initial CCU state restored, no soft-connect, no published service, no writes
outside the masks, and clean recovery/protected hashes. A software fixture must
reject conflicts and cover failed write/readback plus retained cleanup state.

Then bind the original PIO EP0/endpoint transport to the exact controller ABI
in [the controller draft](7e18-usb-controller-abi.md) and
[the publication draft](7e18-usb-publication-abi.md). Preserve the stock family
control receiver, deferred address and real request completions. Publish only
after the original concrete provider, workloop, description and every hardware
hook are ready; let stock Mux/PTP register normally. Validate actual endpoint
requirements rather than assuming the plist is a wire descriptor. Real bus
reset/SETUP, enumeration and `ideviceinfo` are the following acceptance gates.
USB networking remains after Mux and ordinary laptop pairing.
