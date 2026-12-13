# 44. Private São Paulo timezone for 7E18

The owner selected `America/Sao_Paulo` for the PinePhone's 3.1.3 profile. Its
private timezone data and localtime link are physically installed and verified.
The final recovery report is complete: all 12 region comparisons match, the
root and data filesystems pass read-only checks, 611 staged files verify, and
automount is resumed. The visible lock/home clock still needs owner acceptance.
[Validation and pinned receipts](../validation/pinephone-private-timezone.json).

The [native calendar correction](43-pinephone-native-calendar.md) keeps hardware
and XNU time in UTC. Local timezone selection is separate. The private data
previously selected `US/Pacific`; its English `en_US` preferences remain intact.
The stock 7E18 São Paulo table agrees with current data on 7 October, but predicts
obsolete daylight saving from 18 October 2026. At 14:01:11 UTC:

| Date | Stock 7E18 São Paulo | Installed current data |
| --- | --- | --- |
| 7 October 2026 | 11:01:11, UTC−03 | 11:01:11, UTC−03 |
| 18 October 2026 | 12:01:11, UTC−02 | 11:01:11, UTC−03 |
| 1 November 2026 | 12:01:11, UTC−02 | 11:01:11, UTC−03 |
| 1 January 2027 | 12:01:11, UTC−02 | 11:01:11, UTC−03 |

Current host IANA `2026c` data is retained in ignored work evidence. Its complete
32-bit transition table was encoded as the stock-compatible TZif version 1
format: 529 bytes, 91 transitions, three types and 12 abbreviation bytes. The
private table matches the current host at all four dates above and at 96 monthly
samples, covering January 2026 through December 2033. This covers the remaining
years supported by the native six-bit RTC decoder; future timezone-law changes
would require refreshing the private data.

The only guest changes are two directories, the root-owned `0444` timezone file
at `/private/var/db/timezone/zoneinfo/America/Sao_Paulo`, and the existing
root-owned localtime symlink. The final link target is:

```text
/usr/share/zoneinfo/../../../private/var/db/timezone/zoneinfo/America/Sao_Paulo
```

This resolves to the private file through the existing `/var -> private/var`
root symlink. Actual 7E18 libSystem reads `/var/db/timezone/localtime`; its
`tzset` wall-time loader supplies that path when the timezone environment is
absent. CoreFoundation 478.52.0 reads the same link, strips the matching
`/usr/share/zoneinfo/` prefix and constructs the file URL relative to that base.
The prefix preserves that selection flow while the three parent components
resolve to the private file. The firmware's calls to path-component append and
file-byte loading were checked independently against the
[public CoreFoundation reference](https://raw.githubusercontent.com/apple-oss-distributions/CF/CF-476.19/CFTimeZone.c).
Full CFURL conversion and UI/ICU behavior were not executed in this offline
review. No timezone override appeared in the inspected private preferences;
live process `TZ`/`TZFILE` environment was not captured.

The initial data installation and the final symlink revision each preserve a
full rollback. The final revision writes two 512-byte sectors inside the
approved private-data window; its complete 512 MiB physical readback is
byte-identical to the prepared candidate. All 35 photo and thumbnail artifacts,
including 11 original photos/screenshots, retain their hashes. Root, signed
userland text, kernel/input profiles, M68/N45, GPT and bootloader are unchanged
by this timezone operation. No Apple or carrier service was contacted.

With continuous UART capture running, compare the next 7E18 lock/home clock to
São Paulo time on the laptop, UTC−03. Record the selected profile, UART receipt
and owner result. A correct UTC boot marker and a verified localtime file alone
do not establish that the visible clock or ICU formatting uses the intended zone.
