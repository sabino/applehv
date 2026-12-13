# PHY0 serial initialization after transport4, 7 October 2026

The next bounded candidate should add the original A64 serial initialization
below, while keeping the existing controller, clock, PHY lease and ANX/PMIC
policy. This is a confirmed missing initialization step, not a confirmed cause
of transport4's absent host reset. Root reports successful native clock/PHY
admission and soft-connect register readback, but zero reset/setup events and
no new laptop USB device. This helper performed no phone, UART, device, SSH,
automount, staging or profile access.

## Primary-source comparison

Both pinned drivers select A64's serial command port at `0x01c19410`, clear
PMU0 SIDDQ at `0x01c1a810` bit 1 after clock/reset admission, and issue the
same fixed initialization vector:

| Hidden serial address | Data | Bit count | Scope |
| --- | --- | --- | --- |
| `0x0c` | `1` | 1 | Resistor calibration, shared by both PHYs |
| `0x20` | `0x14` | 5 | PHY0 transmit magnitude/rate defaults |
| `0x2a` | `3` | 2 | PHY0 disconnect threshold default |

The existing lease admits SIDDQ, route and ISCR fields; it does not program
these hidden fields. The A64 configuration does not use A83T's
`siddq_in_base` route. The serial-port observation `2` is therefore not a
PMU0 SIDDQ measurement. [Linux v6.12 PHY driver](https://github.com/torvalds/linux/blob/v6.12/drivers/phy/allwinner/phy-sun4i-usb.c)

The serial protocol explicitly writes a 32-bit zero before each transaction.
Each bit uses address bits 8–15, data bit 7 and a PHY0 bit-0 pulse, with
32-bit address writes and byte data/strobe writes. The complete vector has
eight pulses and 35 bounded writes. PHY1 uses a different strobe. U-Boot's
MUSB configuration skips PHY0 HCI passby, whereas Linux's generic init sets
passby. Do not add the `0x701` passby mask blindly alongside this candidate.
[U-Boot v2023.07 PHY driver](https://github.com/u-boot/u-boot/blob/v2023.07/drivers/phy/allwinner/phy-sun4i-usb.c)

Neither pinned driver exposes a hidden-field readback or restores the vector
on exit. Command-port values only show transport state. The A64 manual's
USB overview does not establish a hidden-register read mechanism or analog
settling/lock-complete timing. No new delay, calibration polling, squelch
tuning, PHY1 write, HCI write or host VBUS action is inferred.

## Handoff and Type-C boundaries

The retained [handoff comparison](../120-pinephone-firmware-handoff.md)
reports matching disabled/asserted OTG/host/PHY0/PHY1 clocks/resets under both
loaders. It does not capture hidden serial PHY state. LDO_IO1 differs
(Tow-Boot off/3.3 V selector, SD on/1.8 V); FLDO1 is a separate HSIC consumer.
Neither observation authorizes enabling a rail to compensate for this gap.

Visual inspection of the released v1.2a schematic, sheet 13, shows USB0 D+/D−
connected to the USB-DP/DM nets and J1300, outside ANX7688's high-speed/DP
paths. This is a board-reference fact, not a measurement of the current board
revision or cable. [PINE64 released schematic](https://files.pine64.org/doc/PinePhone/PinePhone%20v1.2a%20Released%20Schematic.pdf)

ANX's developer documents USB-A/BC1.2 operation with ANX shut down, while PD
requires initialized ANX firmware and CC communication. CC also controls data
role. Thus measured VBUS alone does not establish correct Type-C data role;
a C-to-C route remains an alternative hypothesis. Record the actual host
connector/cable type, retain the current ANX policy, and do not conflate the
USB2 wiring with proof that CC negotiation is irrelevant.
[ANX7688 developer notes](https://xnux.eu/devices/feature/anx7688.html)

## Original bounded implementation and required parent hooks

`platform/native/pinephone-xnu-usb/phy_serial.c/.h` accepts callbacks bounded
to the single Device-mapped command port: `read32/write32/read8/write8`,
`barrier`, IRQ-preserving `enter/leave` and `exclusive_ready`.

The parent predicate must prove acquisition from an initially asserted PHY0
reset, current exact clock/reset ownership, disconnected controller, inactive
PHY1 and both host companions, and exclusive serial/common-calibration
ownership. It runs before every write, including immediately before each
high pulse. Root owns the native adapter and predicate; this helper did not
modify shared build/publication/clock/transport sources.

`apply` records attempted/completed pulses and transactions separately.
`verify_command` checks the completed command shadow. Neither is an analog or
electrical acceptance claim. A sticky `reset_required` claim is set before
any attempted high pulse, including a write that fails after possibly taking
effect. The state cannot be reused. Parent cleanup must retain PHY lifetime
ownership while this claim is set; whole-system reset/recovery is the exit.

`restore_command` may restore only saved address/data transport bits `ff80`,
preserving other live fields. It requires both strobes idle and exact known
or last-ambiguous command ownership. A foreign field, active strobe or failed
callback retains ownership. Command restoration never clears the reset claim
and never attempts an inverse hidden pulse. Reset clearing the hidden fields
is not independently proved; recovered Jumpdrive performs its own PHY init.

The proposed physical trial remains a finite 120-second COW/RTC recovery
sibling. Issue the serial vector while disconnected, then verify current
clock/PHY/cable admission before soft-connect. Record command observations,
raw reset/setup events, laptop kernel messages and `lsusb`; enumeration is the
first electrical acceptance gate. If feasible through the already owned
mapping, observe PMU0 base `0x01c1a800` read-only to distinguish inherited HCI
passby from the separately handled SIDDQ register. No passby write is part
of this candidate. Finally require automatic Jumpdrive recovery and the normal
protected-region/filesystem checks. Failure does not authorize a second
unbounded tuning or Type-C/PMIC experiment.

## Offline proof and remaining unknowns

The focused host fixture passes with UBSan and checks exact bit/pulse order,
both-strobe admission, every exclusivity revocation point, each callback
failure with applied/unapplied writes, missing-write readback, foreign command
ownership, cleanup retries and permanently retained reset claims. The A53
ARM object builds freestanding with no undefined imports. These are synthetic
proofs; no electrical behavior has been accepted.

Receipt: `work/usb-phy-diagnosis-20261007-001/diagnosis.json`. It records source
hashes and focused commands; originals and earlier daily candidates remain
unchanged. Actual hidden analog values, analog completion timing, the current
cable's CC/data role, inherited PMU0 passby and root's native integration are
still unverified. No full suite or physical trial was run by this helper.
