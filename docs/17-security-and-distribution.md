# 17. Security, rights and distribution boundaries

## Distribution model

The repository contains original scaffold code, documentation, source references, synthetic tests, tracked patches for external open-source projects, and source-only builders for private firmware work copies. It contains no Apple firmware, extracted operating-system assets, decryption keys, modified Apple binaries or Apple-derived binary patch payloads. Exact-build guards and original transformation source are tracked so another owner can reproduce the private outputs locally. The project is not affiliated with Apple, PINE64 or the referenced upstream projects.

Original scaffold code is offered under MIT. External source trees and [their replayable patches](../integrations/README.md) retain their own licensing boundaries. The QEMU patch series includes separately licensed S5LBox code and its notice. Before incorporating, linking or redistributing upstream implementation code, review the applicable notices and obligations. An external process boundary simplifies the initial source layout but does not resolve every distribution or product-licensing question.

A user-supplied IPSW avoids bundling proprietary material; it does not by itself establish permission to decrypt, modify, run on other hardware or redistribute derived work. Applicable rights and restrictions depend on circumstances and jurisdiction. This document sets engineering boundaries and is not a legal opinion. Obtain appropriate review before public distribution of firmware-derived artifacts or a commercial product.

## Threat model

Treat guest firmware as untrusted input, even when historically interesting. The initial assets are local, user-selected and immutable originals. The emulator process can still contain parser or device-model bugs. Copying inputs protects their integrity but does not sandbox the emulator or protect every host file.

Run experiments under an unprivileged account with a narrowly accessible work directory. Keep networking disabled initially. Avoid production credentials and sensitive host mounts. Never expose a debug monitor or guest service to the public network as a convenience.

## What tooling does not do

The public preparation entry point does not obtain device secrets, exploit a third-party system, defeat a boot signature, escalate privileges, install a host kernel module or write a raw phone disk. Separate physical staging scripts require the reviewed device and rollback procedure. The local activation research uses synthetic identities and exact-build guards for the owner's PinePhone and isolated emulators; it does not contact Apple services, target a genuine Apple device or redistribute modified firmware. The host reporter uses a read-only capability query. The source-bootstrap script fetches an explicitly pinned public source tree and replays its tracked patches; it is never run implicitly by tests.

The ZIP and Mach-O parsers apply bounds and type checks, but are not presented as security-audited universal parsers. Controlled local directories remain required because filesystem races and unusual metadata are not comprehensively sandboxed.

## Bare-metal responsibilities

A future EL2 implementation must reserve its own memory and firmware regions, validate guest transactions and handle unexpected exceptions safely. Physical DMA devices require their own reviewed isolation strategy. Guest translation alone is not proof that a host peripheral cannot write outside a buffer.

Do not let guest shutdown, frequency changes, battery values or radio commands directly control actual hardware by default. The host policy owns recovery, thermal limits, storage flush and physical power. The phone must remain recoverable after a failed guest or host experiment.

## Public evidence hygiene

Publish source revision, test descriptions, synthetic traces, error categories and suitable hashes. Review logs for usernames, paths, serial numbers, account data and proprietary byte dumps. Do not commit private manifests merely because they are JSON. The ignored `firmware/`, `work/`, `vendor/`, build directories and common binary extensions provide a first barrier, not a complete audit.

The repository audit rejects prohibited source-tree artifacts and verifies JSON structure. It does not scan for every secret or establish a legal clean-room process. Review staged Git changes before publishing; deleted secrets can remain in history.

## Reporting problems

For scaffold bugs, supply a minimal original synthetic reproduction where possible, tool versions, expected behavior and actual output. For physical-host safety findings, stop the hardware experiment and document the board and exact operations privately until reviewed. Do not publish device secrets or exploit details as a substitute for a diagnostic description.
