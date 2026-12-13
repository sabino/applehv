# 60. PinePhone audio and modem source boundaries

These references guide later physical adapters. They do not establish audio
or telephony support in the current native XNU experiment.

## Board audio routing

The inspected [Linux PinePhone device tree](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi)
is pinned at `f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd`; its saved file hash is
`de3d17846a5bcac860980b13243d0077e8985197825b940a7b9f84da1313537c`.

| Connection | Source declaration |
| --- | --- |
| Main speaker | LINEOUT through speaker amplifier; PC7 enables it, active high |
| Receiver | EARPIECE route |
| Headphones | HP route |
| Internal microphone | MIC1 with MBIAS |
| Headset microphone | MIC2 with HBIAS |
| Debug serial | UART0 using the PB pin group |
| Modem serial | UART3; comment says hardware flow control cannot be used |

The explicit `dai-link@2` is Bluetooth SCO. It should not be mistaken for
the modem audio connection. The supplied description of the headphone/UART
switch isolation and unused analog pins still needs a board-revision schematic
check; this tree alone does not verify every electrical detail.

For the port, separate the userspace CoreAudio discovery contract from codec,
DMA, clock and analog routing work. First establish what MeCCA requests and
why no default object is selected. Then build an explicit audio service and
test its timing/buffering contract before enabling physical speaker output.
The board tree is a hardware reference, not a loadable XNU driver.

## Modem firmware

The [Modem Distro repository](https://github.com/the-modem-distro/pinephone_modem_sdk)
builds software running on the EG25-G modem itself, including its bootloader,
kernel and userspace. Its documented AT-command extensions and audio support
are useful references for a future host adapter. The
[release page](https://github.com/the-modem-distro/pinephone_modem_sdk/releases)
currently identifies version 0.8.0; no release asset was installed or flashed.

Our host still needs transport, power management and an adapter for the
original iPhone telephony expectations. The modem project does not supply
those XNU/CommCenter interfaces. A modem firmware replacement is not required
to investigate the current media-server crash or bring up the framebuffer.

The owner requires physical M68 activation acceptance before this modem work
becomes the next integration gate. The activation experiment's ban on Apple or
carrier activation-service traffic does not ban EG25-G transport development
or cellular communication. Later physical tests may use the EG25-G's own
identity and a SIM/account or private cellular test network the owner is
authorized to use. They must not copy an iPhone identity or claim telephony
success from CommCenter process startup alone. Each transport, registration,
call, SMS, audio-route, and recovery result needs its own evidence.

See [the current display and media boundary](59-native-display-service.md).
