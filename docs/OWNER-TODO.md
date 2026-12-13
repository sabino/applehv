# Owner checks after unattended work

The eMMC menu now selects the daily profiles below. Their bounded COW siblings
pass UART launchd, presenting display, battery and touch-client checks.
Production keeps boot/runtime watchdogs off. On 7 October the owner accepted
3.1.3 battery/charging, unlock/touch, Power sleep/wake, upright live Camera,
shutter/thumbnail/Photos, complete Power-slider poweroff and the same photo
after a cold power-on. Continuous UART covered both boots and the final return
to Jumpdrive; fresh recovery and photo evidence are recorded in
[the daily acceptance](../validation/pinephone-owner313-daily-2026-10-07.json).
The owner chose USB trace work next; the remaining 1.1.4 checks stay below.
One delayed-attach trial now passes discovery, pairing, paired ideviceinfo,
syslog, AFC and read-only ifuse with one phone-side reconnect and **no host
restart**. The exact candidate is `iphone313-emmc-usb-reconnect2`; it is an
unattended RAM-COW trial, not a daily-menu promotion. No new eyes/hands step is
needed for this result. A second cold-boot repeat and cable lifetime remain
automatic work after the requested pause. Existing hand checks below are
unchanged; networking Safari and audible playback await concrete profiles.
[Phone-side retry](drafts/7e18-usb-phone-reconnect.md).

Earlier USB checkpoints (the current result above supersedes their preflight
limitation):

The listener-gated USB trial now passes stock local pairing, ideviceinfo,
syslog and AFC retrieval of an accepted Camera Roll photo. It returns to eMMC
Jumpdrive automatically; recovery verifies 12 protected intervals and 812 boot
files and 7E18 HFS/FAT, with automount restored. The same-profile repeat passes
UDID stability and all local services, but still needs the authorized host
restart after an initial ValidatePair receive timeout. Its final readback also
passes 12 protected intervals and 812 boot files and 7E18 HFS/FAT; FAT bytes match
the first boot, automount is restored and the phone is in read-only Jumpdrive.
Production USB, automatic preflight without that fallback, clean controller
unload and repeated cable reconnection remain separate gates.
[Captured result](../validation/pinephone-usb-local-services-2026-10-07.json).

The unattended third boot also validates an owned read-only ifuse media mount:
DCIM and the accepted Camera Roll photo read correctly, then the mount/child
are released. idevicebackup2 reports the absent mobilebackup2 service; 7E18
has the older mobilebackup service. Automatic preflight without restarting
usbmuxd remains open. No hand check is needed for these results.
Networking Safari and audible audio checks will be added with exact profiles
once their automatic driver gates pass; neither is ready to select yet.

USB capture access is fixed after the owner's live approval on 7 October.
The usbmon nodes are root:operator/mode0640; a persistent udev rule and boot
module entry are installed. Ordinary UID1000 read-open and bounded capture
pass. Future USB trials require no desktop elevation prompt. Optional kernel
logs are available through the user-readable system journal; `/dev/kmsg`
policy is unchanged. The earlier trace trial receives both stock configuration
sizes and completes SET_CONFIGURATION1→0→1. The listener-gated trial above
now completes stock pairing/info/syslog/AFC; its first boot used the authorized
host restart after readiness. No new owner permission is needed for repeats.
[USB evidence](../validation/pinephone-usb-stall-2026-10-07.json).

The RTC now keeps UTC and the 7E18 private-data timezone is America/Sao_Paulo.
After the USB window, with continuous UART already running, boot the normal
3.1.3 daily entry and compare its lock-screen/status-bar time with the laptop.
Check the date in Settings as well. This visible-clock check is pending;
the timezone readback and UTC initialization have passed.

Ask the agent to start continuous UART capture before these checks. Keep it
recording until you report the result and the phone returns to Jumpdrive.

| Menu entry | Installed profile | Checks |
| --- | --- | --- |
| 3.1.3 | `iphone313-emmc-daily-production1` | Battery/touch/sleep/wake, Camera/Photos, complete poweroff and photo after cold power-on accepted 7 October. Remaining: ordinary stock restart. |
| iPhone 1.1.4 | `m68ap-emmc-daily-production1` | Stay locked beyond 60 seconds: no automatic Camera. Check battery/charging, unlock/touch, open Camera manually and test preview/photo/Photos. Power slider fully off; ordinary restart to selector. This is the new eMMC inherited-rail Camera combination. |
| iPod 1.1.4 | `n45ap-emmc-daily-production1` | Battery/charging, normal lock/home/touch, Power slider fully off and ordinary restart to selector. This profile has no native Camera provider. |

The owner accepted new-photo persistence after Power-slider halt and cold power-on.
This is distinct from the still-pending ordinary native restart check.
Fresh readback preserves every older photo/screenshots hash and finds two new
fully decoded 1600x1200 JPEGs plus a 320x480 screenshot.

The SD override remains preserved; no SD write or bootloader replacement was
made. If the SD is inserted, its existing route takes precedence; these new
menu paths describe the eMMC router. USB services are accepted for the bounded
trial above; daily USB and stock rotation still need separate evidence.

No new partition, bootloader, PMIC or CPU-clock approval is being requested.
Any future work requiring it will be listed here before execution.

For a later graphics comparison, keep continuous UART on and use the installed
`iphone313-emmc-daily-production1` and `m68ap-emmc-daily-production1` entries
for the same unlock/home/app-transition sequence. Report visible smoothness
and tearing. The unattended 128-frame baseline was mostly idle; it does not
replace this check or justify a cache-policy change.

For accelerometer calibration, use the guarded
`iphone313-emmc-sensor-stream2-normal1` diagnostic. It is the RTC trial route,
not a daily menu entry. Ask the agent to arm it and start continuous UART
before each orientation; keep capture running through your result and automatic
Jumpdrive recovery. Hold one face steady from before boot until the agent
confirms the 100 samples and recovery. Repeat for these six positions:

1. Screen facing up.
2. Screen facing down.
3. Top edge pointing up.
4. Top edge pointing down.
5. Left edge pointing up.
6. Left edge pointing down.

Report which position you held for each capture. Look for roughly one gravity
axis and a sign reversal between each pair; the agent will derive the signed
axis mapping from the captured values. The stationary unattended run passed
100 samples and restoration, but does not establish that mapping. This profile
does not publish motion to iOS. Photos rotation needs a later stock-HID profile
after its PM/client lifetime gates pass; there is no rotation-ready profile
to select yet. The separate parent shutdown CLEANUP/CLEAN_STATUS route has
now passed in `iphone313-emmc-sensor-shutdown1`, through pinned code and its
observed success continuation. That finite shutdown diagnostic is not the
calibration profile and does not establish callback join or stock HID lifetime.
