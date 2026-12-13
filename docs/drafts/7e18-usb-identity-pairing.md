# 7E18: synthetic USB identity and ordinary pairing

7 October 2026. Read-only firmware and host-source inspection for AHV-036.
No phone access, guest identity change, pairing attempt, userland modification,
signature/FairPlay change or Apple/carrier service was performed here.

The disconnected publication trial's serial is a transport diagnostic. Its
`SHA1("AppleHV PinePhone 7E18 local USB research")` is
`ff657590e66193a08be205625f8f529d40ed3cb2`; it is **not an accepted match** for
stock lockdownd's identity. Stock 7E18 computes another SHA-1 from its actual
registry-derived identity values. Observe those values before ordinary pairing.

## Exact inputs and stock identity path

The inspected original files are under
`work/iphone1,1-3.1.3-7E18-20261002-001/`:

| File | SHA-256 |
| --- | --- |
| `decoded/kernel.macho` | `0d8cdb339d37cf37a1db2638fff79272ecd63a17764bf7666efa1618725df70c` |
| `root-catalog/tree/SUNorthstarTwo7E18.iPhoneOS/usr/libexec/lockdownd` | `8c0688628bc73cc9fa08986779cdf7107cfe011d0a15c21b2a9fcabc3e18f0be` |
| Accepted eMMC production/current daily `device-tree.bin` | `1752a51fd26ecfcfb6c768b13007b41d20d61550ba2877ad5d6df51063e59439` |

The last hash was checked directly in
`work/emmc-boot-20261006-001/iphone313-emmc-production2/device-tree.bin` and
`work/daily-profiles-20261007-001/iphone313-daily3/device-tree.bin`. Those files
agree byte for byte. This is inspection of the prepared inputs, not a live
registry snapshot or acceptance of the new daily profile.

**Firmware-confirmed kernel path.** `IOPlatformExpert::start` at
`0xc0196ee0` obtains its provider's `serial-number` property at
`0xc0196fa2`, dispatches virtual `createSystemSerialNumberString` through slot
`0x3d4`, then sets `IOPlatformSerialNumber` on that provider at `0xc0196fc0`.
The provider is the `IOPlatformExpertDevice` that lockdownd subsequently matches.
The stock AppleARMPE constructor installs vtable `0xc0324198`; its slot `0x3d4`
is Thumb `0xc031a685`. That override calls `OSData::getBytesNoCopy`, then
`OSString::withCString` at `0xc0164ae5`. It uses the NUL-terminated bytes
directly. The unrelated IODTPlatformExpert implementation at `0xc0196284`
rearranges legacy serial fields and must not be substituted for this contract.

**Firmware-confirmed userland path.** Stock lockdownd's initialization routine
starts at `0xab08`. These are unslid ARM addresses in the original executable:

| Property reported by lockdownd | Measured source / consumer |
| --- | --- |
| `SerialNumber` | `IOServiceMatching("IOPlatformExpertDevice")`; `IORegistryEntryCreateCFProperty("IOPlatformSerialNumber")` at `0xaf18..0xaf28`, then property-table insertion at `0xaf40..0xaf70` |
| `MLBSerialNumber` | Same platform device's `mlb-serial-number` OSData, converted as a C string at `0xaf7c..0xb070`; this is separate from the UDID inputs |
| `InternationalMobileEquipmentIdentity` | `IOServiceNameMatching("baseband")`, its `device-imei` OSData, C-string conversion at `0xb1d8..0xb2ac` |
| `WiFiAddress` | `IOServiceNameMatching("sdio")`, `local-mac-address` OSData via helper `0xa82c`; stored at `0xb36c..0xb3b4` |
| `BluetoothAddress` | Same helper for service name `bluetooth`; stored at `0xb3c8..0xb410` |

The MAC helper reads six bytes and formats lowercase colon-separated hex using
`%02x:%02x:%02x:%02x:%02x:%02x`. These are existing registry properties, not
radio probing or a request to invent functioning Wi-Fi/Bluetooth services.

At `0xc58c..0xc5f4`, lockdownd fetches SerialNumber, IMEI, WiFiAddress and
BluetoothAddress from its property table. At `0xc69c..0xc708`, it appends only
valid CFStrings, in exactly that order, with no separators added. Helper
`0x14cc4` rejects absent/non-string values. Routine `0xa9e8` converts the string
using UTF-8 and computes SHA-1; calls to CC_SHA1_Init/Update/Final are at
`0xaa1c`, `0xaa2c`, `0xaa38`. It formats all 20 digest bytes as 40 lowercase hex
characters and publishes the result as `UniqueDeviceID` at `0xc72c..0xc770`.
For these ASCII source fields the byte length and CFString length agree.

Thus, for this build:

```text
UniqueDeviceID = lowercase_hex(SHA1(SerialNumber || IMEI || WiFiAddress || BluetoothAddress))
```

Missing/non-string values contribute no bytes. An existing empty string also
contributes no bytes. Neither `unique-chip-id` nor MLBSerialNumber is appended
by this measured path. A separate iPod1,1-only branch at `0xc604..0xc674`
substitutes a Wi-Fi value for that model; it is not the default iPhone1,1 path.
A second reordered digest later initializes another property; it must not be
confused with the `UniqueDeviceID` insertion above. No MobileGestalt shim is
needed for this lockdownd path.

## What the accepted PinePhone inputs supply

The archived IPSW tree contains placeholders, not an owner's device identity.
The accepted 6,724-byte trimmed tree retains:

| Input | Actual prepared value |
| --- | --- |
| Root `serial-number` | 32 zero bytes |
| Root `mlb-serial-number` | 32 zero bytes |
| chosen `unique-chip-id` | Eight zero bytes |
| chosen board/chip IDs | Four zero bytes each |
| baseband, sdio, bluetooth nodes | Absent |

The measured AppleARMPE override therefore creates an empty serial OSString.
The trimmed tree supplies no baseband IMEI or radio MAC services. **Inference,
awaiting a live GetValue:** if no other provider/property cache contributes
identity strings, stock lockdownd's UDID is SHA1 of the empty concatenation,
`da39a3ee5e6b4b0d3255bfef95601890afd80709`. Do not promote this prediction to
the USB contract until actual stock GetValue responses confirm it. A live
provider or retained local state can invalidate a static prediction.

## Aligning USB without changing signed userland

The stock USB family consumes an OSString named **`serialNumber`** in the
resolved native DeviceDescription dictionary, not `IOPlatformSerialNumber`.
Its parser at `0xc0480e9c` uses that value for the normal wire string and an
accessory `-R` variant. If absent, it falls back to a platform MAC or a generic
fallback. Publish an explicit bounded 40-hex value and keep unsupported
accessory configurations absent. See the [typed description contract](7e18-usb-controller-abi.md).

Setting `IOPlatformSerialNumber` on our USB controller would not change the
IOPlatformExpertDevice matched by lockdownd. Setting the platform serial to the
UDID itself would cause stock lockdownd to hash that string again. Keep the
platform's human serial, the guest's SHA-1 UDID and the USB description's serial
as three distinct values with measured relationships.

The smallest initial transport trial can preserve all accepted identity inputs:
use the diagnostic USB identifier to reach stock lockdownd, query its identity
without automatic pairing, then change only the original native USB description
to the **observed** synthetic UDID and restart/re-enumerate before pairing.
Keep both diagnostics and the mismatch explicitly unaccepted until that query
succeeds. Do not rewrite host or guest pair records to compensate for mismatch.

For a durable distinct research identity, the clean input is a short ASCII,
NUL-terminated synthetic root `serial-number` in a new guarded work-tree profile,
preserving the 32-byte field width and all unrelated bytes. AppleARMPE then
publishes it through its normal path. No fake radio/baseband service is needed.
Example only, **not installed**: `AHV7E18PINE001` plus zero fill, with absent IMEI,
Wi-Fi and Bluetooth strings, predicts UDID
`1cd7b5f1ebde02497b0723ffac9d2d5970024ca4`. Read the actual values and ensure
the USB string agrees before ordinary pairing. A deliberate later radio-identity
addition can change this old UDID formula; treat that as a reviewed identity
migration with preserved old local pairing state. Use no real MAC, modem ID,
Apple serial, IMEI/ICCID or donor UDID as synthetic input.

Keep global hw.machine/hw.model unchanged. The already authorized exact-build,
exact-process lockdownd iFPGA answer remains caller-specific; USB configd and
the rest of the guest still see iPhone1,1. This study proposes no new activation
or pairing decision override.

## Host compatibility and first acceptance tests

Read-only host checks on 7 October found ideviceinfo/idevicepair 1.4.0 and
usbmuxd 1.1.1. ideviceinfo links libssl.so.3/libcrypto.so.3. Only `--version`,
`--help` and dependency inspection were run, with no device operation.

usbmuxd 1.1.1's `get_serial_callback` reads the USB iSerialNumber string as its
host device identifier. It rewrites a 24-character modern identity; a 40-hex
legacy identity is retained. Confirm the wire descriptor and the host's listed
identifier agree. [Versioned usbmuxd implementation](https://raw.githubusercontent.com/libimobiledevice/usbmuxd/1.1.1/src/usb.c).

Use ideviceinfo `-s` for the first identity queries: its implementation calls
`lockdownd_client_new`, while the default uses the pairing handshake. Query
only ProductVersion, SerialNumber and UniqueDeviceID initially. A transport
probe under a diagnostic host identifier can therefore observe the guest's
own identity before pairing. [Versioned ideviceinfo implementation](https://raw.githubusercontent.com/libimobiledevice/libimobiledevice/1.4.0/tools/ideviceinfo.c).

Once identifiers agree, ordinary 1.4.0 pairing reads/stores the pair record
under the selected host device identifier, retrieves the guest DevicePublicKey,
performs normal Pair/ValidatePair, then StartSession. Its pre-iOS7 branch
explicitly validates the pair. Preserve failures and use local state belonging
to this synthetic research identity; do not transplant donor records or skip
the stock checks. [Versioned lockdown client](https://raw.githubusercontent.com/libimobiledevice/libimobiledevice/1.4.0/src/lockdown.c).

For devices older than iOS10, the 1.4.0 OpenSSL connection code selects TLS1.0.
It applies compatibility settings within the device connection's SSL context,
including legacy-server handling on OpenSSL3. This is a reason to try the
installed client first, not proof of a successful 7E18 session. If it fails,
record the real SSL error, negotiated protocol/cipher and stock guest response;
keep laptop-wide crypto settings unchanged. An isolated compatible client must
still perform ordinary pairing and stock session authentication.
[Versioned device TLS implementation](https://raw.githubusercontent.com/libimobiledevice/libimobiledevice/1.4.0/src/idevice.c).

Acceptance, in order:

1. A bounded root-owned hardware trial enumerates with honest PTP/Mux endpoints,
   UART capture active, and a captured iSerialNumber.
2. Unpaired `ideviceinfo -s -u <diagnostic-host-ID> -k ProductVersion` reports
   3.1.3; separate SerialNumber/UniqueDeviceID queries return stock values.
3. Rebuild only the original synthetic USB description (or a separately reviewed
   deterministic identity-input profile). After re-enumeration, USB serial,
   usbmuxd identity and stock UniqueDeviceID agree exactly and remain stable
   across restart. Reject any real-device identity source.
4. `idevicepair -u <matched-synthetic-ID> pair`, then `validate`, and normal
   `ideviceinfo` complete. Preserve ordinary local records and the actual
   legacy TLS result; a simple unpaired query alone does not pass pairing.
5. Sustain idevicesyslog and retrieve an accepted saved camera JPEG through AFC,
   verify its byte hash, decode it, and repeat after a reboot. Screenshotr still
   has the separate stock developer-service availability gate documented in the
   [USB/Wi-Fi study](7e18-usb-wifi-feasibility.md).

These are proposed root-owned acceptance operations. None was executed by
this read-only study, and USB enumeration/pairing/TLS remain unaccepted here.
