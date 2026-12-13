# 41. The embedded 4A102 block-device vtable

Active issue: AHV-020. Date: 24 September 2026. This narrows the ABI for an original A64 MMC-to-XNU adapter. It does not build, link or load that adapter.

The Ghidra MCP analyzed the private 4A102 `kernel.raw` Mach-O (SHA-256 `82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f`). The `IOBlockStorageDevice` constructor installs a vtable at `0xc0461004`. Reading this table from `0x34c` through `0x3a8` showed 24 Thumb function pointers. Nineteen consecutive entries, `0x354` through `0x39c`, point to `0xc012646d`; Ghidra identifies the underlying `0xc012646c` function as `___cxa_pure_virtual`, which calls panic. Their order matches the 19 pure virtual declarations in Apple's [IOStorageFamily-89 device header](https://github.com/apple-oss-distributions/IOStorageFamily/blob/IOStorageFamily-89/IOBlockStorageDevice.h). The [source pin](../integrations/sources.json) fixes the reference checkout at commit `e34c48dcd1240b0dd0f6461585893ffda3655af0`.

The complete observed slot suffix and source-order method names are in [the machine-readable map](../specs/guest/4a102-block-device-vtable.json). The methods most directly needed for the first synthetic-card attach are:

| Offset | Method from source order | Embedded base target |
| --- | --- | --- |
| `0x378` | `reportBlockSize` | pure virtual |
| `0x38c` | `reportMaxValidBlock` | pure virtual |
| `0x390` | `reportMediaState` | pure virtual |
| `0x398` | `reportRemovability` | pure virtual |
| `0x39c` | `reportWriteProtection` | pure virtual |
| `0x3a0` | legacy 64-bit `doAsyncReadWrite` | `0xc0455939` adapter |

The immediately preceding `0x34c`/`0x350` entries are base defaults for deprecated 32-bit asynchronous/synchronous read/write, both returning unsupported. The embedded `0x3a0` implementation rejects block values above 32 bits and otherwise calls `0x34c`. The current 4A102 driver request path calls `0x3a0` directly, so an adapter must either override the legacy 64-bit entry or make the 32-bit fallback safe and complete the request through the observed completion convention. The table's `0x3a4`/`0x3a8` base defaults correspond by source order to write-cache state methods. Method names are inferred from the version-pinned source declaration order; the target addresses and pure-virtual status are measured in the embedded binary. This does not prove every runtime calling convention or that a public-source object could be loaded unchanged.

`scripts/verify_private_block_device_vtable.py` checks the exact private Mach-O hash, maps virtual addresses through its file-backed Mach-O segments and compares all 24 slot pointers against the source-tracked map. It refuses paths outside ignored `work/`, a changed hash, missing or overlapping mappings, an unexpected slot layout and an existing evidence directory. The private positive run matched all 24 entries and preserved the input. A synthetic regression changes one block-size slot target and checks that verification fails. [Compact evidence](../validation/pinephone-xnu-block-vtable-2026-09-24.json) records hashes; the private report remains under ignored `work/private-block-device-vtable-001/`.

Reproduce only with the privately prepared input and a new output directory:

```sh
python3 scripts/verify_private_block_device_vtable.py \
  --source work/iphone-4a102-preparation-001/kernel.raw \
  --expect-sha256 82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f \
  --out work/private-block-device-vtable-next
```

Next acceptance is an original `IOBlockStorageDevice`-compatible object that implements these methods and the remaining pure virtuals, publishes itself to XNU's existing `IOBlockStorageDriver`, and fulfills one 512-byte read from the A64 MMC0 controller. The existing Apple partition matcher must then inspect a disposable synthetic GPT card. Module packaging, constructors/meta-class registration, memory-descriptor access and asynchronous completion ABI must be verified before attempting a private kernel integration. None of those occurred in this vtable check, and it does not advance the independent iPhone M68AP boot, display/touch, Wi-Fi, modem or physical image gates.
