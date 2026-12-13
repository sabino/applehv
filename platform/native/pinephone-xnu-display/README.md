# Shared native display service

The original display service copies one validated 320×480 BGRA surface to the
PinePhone scanout buffer. It retains the guest's IOMobileFramebuffer service,
user client, swap completion and software frame notifications. The panel path
centers a 2× copy on the 720×1440 scanout and uses the existing native backlight
implementation.

The same implementation supports the reviewed 4A102 CoreSurface and 7E18
IOSurface layouts. [The binding table](../../../specs/guest/native-bindings.json)
records object offsets, callback addresses and instruction states, virtual
method slots and original method values under each original kernel SHA-256.
[The validator](../../../applehv/display_bindings.py) rejects incomplete or
overlapping layouts and checks original method values through a caller-provided
bounded reader before private integration. Existing callers that omit the
optional layout retain the 4A102 layout.

From the repository root, an unbound build is:

```sh
python scripts/build_pinephone_xnu_display.py --out work/display-unbound
```

Add `--kernel-sha256 <original-kernel-sha256> --build 4A102` or `--build 7E18`
to generate and compile the selected bindings into the relocatable object.
The hash and build must agree. Output directories must be new. The report
records source hashes, generated binding hash, exports and unresolved symbols,
and checks that the Thumb, fixed-r9, soft-float object contains no SIMD
instructions. Building does not publish a device-tree node, install methods,
reserve RAM, configure userspace, or execute a guest.

The 7E18 contract includes the IOSurface descriptor's optional device argument,
the default swap's source rectangle, and a second memory-validation method.
The Samsung gamma-register method returns the existing unsupported status.
Private integration must reserve the separate default-surface and scanout
regions and verify every original method value before replacing a slot.

The reviewed 7E18 QuartzCore image has an existing software renderer selected
with `CA_ENABLE_MBX2D=0`, `CA_ENABLE_OGL=0`, and `CA_AUTO_ENABLE_OGL=0` in the
compositor process environment. The binding table records that selection;
the build tool does not install it. It is not a GPU implementation. The native
copy path supports the validated single-surface contract only.

The host fixture exercises both explicit layouts and the legacy default in
RAM and panel geometry, including surface bounds, queue completion, console
ownership, blanking, wake and brightness. A successful build or fixture does
not establish guest compositor startup or physical panel output; those require
separate execution evidence.
