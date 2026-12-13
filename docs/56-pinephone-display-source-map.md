# 56. PinePhone display and board implementation references

AHV-020 source survey. These references concern the original A64 PinePhone;
PinePhone Pro/RK3399 posts on the same sites are a different platform. This is
source inspection, not a new local display driver or physical boot result.

## Confirmed board revision and schematic

The target handset is confirmed as PinePhone revision 1.2a. PINE64 describes
this revision as beginning shipment in Q3 2020 and labels its schematic as
the postmarketOS Community Edition revision dated 2020-06-08. The PDF was
visually reviewed on sheet 11 (LCM/CTP) and sheet 8 (audio); it is a board
wiring reference, not evidence that this project's display or audio backend
has been tested on the handset.

Sheet 11 shows the A64's four MIPI-DSI data pairs and clock pair routed to the
LCD FPC, alongside LCD reset/tearing-effect and the backlight LED path. The
backlight uses an AP3127B025 boost circuit with `PH10-LCD-BL-EN` and
`PL10-LCD-PWM`. Touch is separately wired over `TWI0-SCK`/`TWI0-SDA`, with
`CTP-INT` and `CTP-RST`; use the full schematic when tracing its supplies and
connector pin numbering. Sheet 8 documents analog headphone, microphone,
receiver and speaker paths; those are distinct from the PCM/I2S digital
transport and do not establish an audio output implementation here.

The revision page records a repaired touchscreen dead spot, antenna changes,
and a USB-C CC switch change for video-out/OTG. It also says the v1.2
backlight issue remains and describes reduced brightness when a VBUS-powered
device is connected; the later v1.2b hardware fix is not part of this target.
Treat those notes as board-revision guidance, not observed symptoms on this
specific handset.

Sources: [PINE64 v1.2a revision page](https://pine64.org/documentation/PinePhone/Revisions/PinePhone_v1.2a/),
[released schematic PDF](https://files.pine64.org/doc/PinePhone/PinePhone%20v1.2a%20Released%20Schematic.pdf).

## Most useful paths

| Reference | Application to this project | Boundary |
| --- | --- | --- |
| [Lup Yuen: DSI](https://lupyuen.github.io/articles/dsi) and [DSI prototype](https://lupyuen.github.io/articles/dsi2) | Explain panel commands, packet encoding, DSI/D-PHY and the relation to DE/TCON. | Early prototype; follow the later C implementation. The QEMU example tests packet construction on `virt`, not a complete PinePhone display model. |
| [Apache NuttX PinePhone](https://nuttx.apache.org/docs/latest/platforms/arm64/a64/boards/pinephone/index.html) | Existing LCD and LVGL/touch board configurations and actual A64/PinePhone driver source. | NuttX services, ARM64 memory/cache handling and input API require adaptation to our AArch32 XNU target. |
| [p-boot](https://xnux.eu/p-boot/) and [README](https://xff.cz/git/p-boot/tree/README) | Independent bootloader with physical display initialization, framebuffer handoff, boot choice and early diagnostics. | Its existing handoff targets ATF/Linux; it does not load XNU automatically. Keep GPL provenance if adopting code. No bootloader replacement selected yet. |
| [megi development log](https://xnux.eu/log/) | Driver author experiments, display timing, power and board quirks. | Check post date, board revision and current source before applying historical workarounds. |
| [A64 reference index](https://linux-sunxi.org/A64) | Links to manufacturer manuals, memory map, FEL and peripheral references. | Use original manuals and board source for register facts; shared Allwinner IP does not make board pinmux/DRAM/clocks interchangeable. |
| [Contributions](https://xnux.eu/contribute.html) and [news](https://xnux.eu/news.html) | Find maintained kernel source, USB-C/ANX7688, modem power and audio work. | Linux drivers provide hardware reference; XNU integration and Apple-facing interfaces remain work. |

## Pinned NuttX inspection

Inspected `apache/nuttx` commit `026f77d940524addbd4b2b278f23765f3e45dd82`.
These five source files were fetched by exact revision into ignored work space;
no upstream code was copied into the project's MIT implementation.

| Path | SHA-256 |
| --- | --- |
| `boards/arm64/a64/pinephone/src/pinephone_display.c` | `1bb3db0955a304cfa7214c651b8266928b357d5e0cd8d6582725653fd00e0a98` |
| `boards/arm64/a64/pinephone/src/pinephone_lcd.c` | `d95d85b272ee0d42bccab3f870f2c125b40270f6b881cd4683e3902a37ea6281` |
| `boards/arm64/a64/pinephone/src/pinephone_touch.c` | `e21dd2bab3066960b56bd6b53f378a9a188f7886226a3affb9441393f94826f7` |
| `arch/arm64/src/a64/a64_mipi_dsi.c` | `d8b98040008435c58a716b3251b9d7df830e3f73e16cb60987101a9e1f704145` |
| `arch/arm64/src/a64/a64_de.c` | `7162a9e3d6c7dcc314c43879614b4d0a3a57ec0c11fdd20b0a25ac2ffe012dc9` |

[Board display source at this revision](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/boards/arm64/a64/pinephone/src/pinephone_display.c)
provides the concrete starting sequence in `up_fbinitialize`: backlight,
TCON0, asserted panel reset, PMIC, settling delay, DSI and D-PHY, released
reset and settling delay, panel commands, high-speed DSI, DE, then framebuffer
scanout. This sequence does not invoke Mali. The board code's update-area path
contains a documented unexplained framebuffer self-copy workaround; do not
carry that into XNU as a cache-coherency solution. Define and test memory
attributes, DMA visibility and cache maintenance explicitly. Initialization
failure/retry behavior also deserves review before reuse.

[Touch board source](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/boards/arm64/a64/pinephone/src/pinephone_touch.c)
uses Goodix GT917S/GT9xx, I2C address `0x5d` and PH4 interrupt, and assumes
power was already established by PMIC initialization. The shared GT9xx
protocol driver and A64 TWI/PIO are the next files to inspect. A native XNU
HID service still needs coordinate conversion, contact lifetime, interrupts
and queue semantics. This is unrelated to implementing the old Samsung
ambient-light service that currently blocks a native startup worker.

## Timing and handoff lessons

Megi's [60 Hz and p-boot update](https://xnux.eu/log/023.html) documents a panel
refresh correction, display scaling and reboot-to-FEL/eMMC support. These
are useful for an eventual recovery-capable boot path. Its
[DRM timing investigation](https://xnux.eu/log/080.html) shows why a VSync
interrupt and completed framebuffer presentation must not be treated as the
same event without checking when registers latch. That is a validation case
for our future presentation interface, not a reason to copy a fixed Linux
delay into XNU. [Backlight experiments](https://xnux.eu/log/079.html) are
additional physical validation guidance.

## Implementation order and acceptance

1. Continue the measured XNU display/HID service work described in
   [chapter 55](55-native-graphics-dependencies.md). Physical panel code alone
   cannot satisfy the original GraphicsServices user-client contract.
2. Define a small physical display backend from the pinned references:
   explicit init state/errors, bounded MMIO polling, framebuffer address,
   stride/format/dimensions, cache policy and ownership at handoff. Retain
   upstream licenses and attribution for any adopted implementation.
3. Exercise packet encoding and MMIO ordering with host tests; extend the
   partial QEMU display model only with documented behavior and error paths.
   Keep its current direct RAM scanout identified as a test facility.
4. First physical acceptance: stable test pattern and changing text counter
   on the original PinePhone panel, followed by XNU console handoff without
   losing scanout. A passing synthetic/QEMU check does not establish this.
5. Add GT917S input and end-to-end XNU events, then software graphics with
   correct buffer/VSync semantics. Mali acceleration follows that baseline.

The p-boot remote HEAD resolved to `c3b23c674794e97280bc7172f57b058a58dfdca8`;
only its README and project documentation were inspected, not a source-level
display implementation audit.

No NuttX or p-boot build was run in this survey. No packages were installed,
no media were written and no PMIC settings were changed. The existing
Jumpdrive-derived boot path stays in place pending a reviewed integration.

## Cold-boot and DRAM references

The user also supplied the [OSDev PinePhone guide](https://wiki.osdev.org/PinePhone)
and [DRAM initialization notes](https://wiki.osdev.org/PinePhone/DRAM_initialization).
They are useful for understanding the SRAM-to-DRAM boundary and a future
cold-boot model. The general page explicitly targets board 1.2b and contains
unfinished sections; the DRAM author labels the sequence experimental and
derived from U-Boot. Treat them as investigation leads, not a validated
replacement for the current board bootloader.

The primary [U-Boot PinePhone configuration](https://github.com/u-boot/u-boot/blob/master/configs/pinephone_defconfig)
selects SPL, A64, LPDDR3 stock settings and a 552 MHz DRAM clock. Its
[DRAM implementation](https://github.com/u-boot/u-boot/blob/master/arch/arm/mach-sunxi/dram_sunxi_dw.c)
contains initialization/training and A64 memory-bus handling. These URLs
were read for comparison; pin their exact source revision before any build
or integration. No U-Boot changes or physical memory tests were performed.

Our physical probe already enters through the card's U-Boot Image handoff,
so it relies on firmware-initialized RAM. Replacing that working stage is
not required to add native XNU drivers. Our partial QEMU machine similarly
starts with modeled RAM available and does not validate boot-ROM DRAM
training. Preserve this boundary in test claims. A later complete cold-boot
emulator needs controller state, reset/clock sequencing and training/error
behavior; physical correctness additionally needs hardware memory tests.
