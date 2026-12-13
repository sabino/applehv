# 44. Bridging the legacy storage completion ABI

Active issue: AHV-020. An original assembly bridge now adapts a six-word AArch32 EABI call to the observed 4A102 storage completion callback. An original guest CPU test checks argument placement and register preservation. This is not an XNU storage driver or a loaded kernel module.

The embedded `IOBlockStorageDriver` calls the provider's legacy 64-bit asynchronous read/write slot with block in `r2/r3`, count in the first two stack words, and the three completion fields by value after it. Its completion helper invokes the action with target in `r0`, parameter in `r1`, status in `r2`, byte-count low word in `r3` and high word at the top of the stack. A normal EABI call with a 64-bit fourth argument places both words on the stack instead. The mismatch would corrupt a transfer's completion count even if its sector data were correct.

These placements were measured in the hash-pinned private kernel identified in [Chapter 41](41-4a102-block-device-vtable.md). A small original compiler comparison also reproduced the difference between `armv6-apple-ios1.1` and `armv8a-none-eabi`. Apple's [ARMv6 ABI documentation](https://developer.apple.com/documentation/xcode/writing-armv6-code-for-ios) describes its stack-alignment differences, but the embedded call sites determine this build's exact interface.

`platform/native/pinephone-xnu-storage/complete.S` takes explicit 32-bit words, rearranges the arguments, calls through `blx`, and preserves the EABI callee-saved registers including `r9`. A null action returns without calling anything. Both ARM and Thumb synthetic receivers pass the argument checks. Each deliberately overwrites `r9`; the caller checks restoration. The negative control uses ordinary EABI placement and must observe the wrong byte count, demonstrating that the test detects the original mismatch.

Run the original CPU probe with a new evidence directory:

```sh
python3 scripts/run_pinephone_storage_abi_probe.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --dtb work/pinephone-arm64-probe-003/card-backup/sun50i-a64-pinephone-1.2.dtb \
  --out work/storage-abi-probe-next
```

The [compact record](../validation/pinephone-storage-completion-abi.json) binds the source, QEMU, image and serial results. The runner refuses existing outputs and rejects missing or contradictory observations.

The same binary review located the embedded concrete `IOFlashBlockDevice` factory and its `attach`/`registerService` sequence. It implements the older 32-bit read method and inherits the checked 64-to-32 fallback, a useful pattern for the first 64 MiB synthetic card. The original MMC implementation still needs its own concrete class registration and lifetime handling, verified memory-descriptor copies and one completed request. A copied base vtable with spoofed class identity was considered and not used. No real descriptor, Apple completion action or filesystem was exercised by this synthetic test.
