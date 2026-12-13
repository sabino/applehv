# 13. Build, development and CLI reference

## Offline build

Run from the repository root with CMake, a C17 compiler and Python 3.10 or later. Python runtime dependencies are standard-library only; installation with pip is optional. The normal test path does not download firmware, upstream source or Python packages.

```sh
make test
make demo
make probe
```

`make test` configures a Debug build, compiles with warnings as errors on GCC/Clang, runs CTest and discovers the Python unittest suite. `make demo` runs the synthetic device test. `make probe` reports the local host environment. Repeated builds reuse the build directory; source inputs are not modified.

An independent sanitizer build is recommended:

```sh
cmake -S . -B build-asan \
  -DCMAKE_BUILD_TYPE=Debug -DAPPLEHV_SANITIZERS=ON
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure
```

A sanitizer pass covers only executed tests. It does not validate an external emulator, every binary parser input, physical hardware or unimplemented CPU paths.

## Freestanding probe

```sh
python3 scripts/build_el2_probe.py
```

The script uses Clang and LLD to create `build/el2-probe/probe.elf` for AArch64. It builds a QEMU-virt-specific UART/capability probe, not a PinePhone image and not a hypervisor. It contains no guest execution, stage-2 translation or Apple code.

On a host that independently has `qemu-system-aarch64`, the separate `scripts/run_el2_probe.sh` requests a software-emulated `virt` machine with virtualization enabled. This ran successfully in the 23 September follow-up. The program waits after reporting; terminate the QEMU process after capturing output. Do not flash this ELF onto a phone.

The separate [AArch32 diagnostic](23-aarch32-cpu-tests.md) builds and executes original supervisor code, including exceptions and stage-1 translation, with a controlled terminal return to EL2:

```sh
python3 scripts/run_cpu_tests.py --out work/cpu-test-001
```

This explicitly launches QEMU TCG, requires `virt-11.1`, and refuses an existing evidence directory. It does not require Apple firmware and is not part of the dependency-light `make test` suite.

`bash scripts/demo_cpu.sh` provides a live serial demonstration and waits for Enter to reboot or `q` + Enter to close. Every boot retains a new evidence directory. The runner also accepts `--live` directly; QEMU's documented character-backend logging captures the same serial stream that reaches the terminal.

## CLI exit codes and outputs

Commands emit JSON unless showing argparse help/version. Success is exit code 0. Trace differences return 1. Recognized input or filesystem errors return 2. `--output` uses exclusive creation and refuses an existing file. No command silently launches a virtual machine or flashes hardware.

| Command | Inputs | Output and boundary |
| --- | --- | --- |
| `doctor` | None | Local compiler/tool paths and environment; no ARM guest test |
| `machines` | None | Research profiles with empty validated-build lists |
| `fixture --out DIR` | New directory | Original synthetic ZIP and Mach-O; not bootable |
| `inspect-ipsw FILE` | Local ZIP/IPSW | Bounded inventory and selected metadata |
| `inspect-8900 FILE` | Local S5L8900 1.0 container | Header, payload format and bounded footer layout; no decryption or execution |
| `inspect-macho FILE` | Raw little-endian 32-bit Mach-O | Header/load-command inventory and bounded 32-bit ARM thread-register decoding; no execution |
| `manifest-create ...` | Four artifact roles and labels | Local paths, content hashes and conservative status |
| `manifest-verify FILE` | Manifest | Recomputed integrity; not Apple authenticity |
| `prepare-run FILE --run-dir DIR --qemu FILE` | Verified artifacts and external binary | Work copies and reviewed command; no launch |
| `compare-traces LEFT RIGHT` | JSONL files | First difference or equal selected records |

Use `python3 -m applehv COMMAND --help` for exact flags. The optional installed entry point is `applehv`; `python3 -m applehv` avoids a package installation entirely.

`prepare-run --sysic-epoch N` explicitly selects the startup SYSIC ID byte on the locally extended QEMU binary. Values must be integers from 0 through 255. Omitting the flag retains the binary's default; it does not infer a hardware revision from a firmware label. The selected value is recorded in the plan. A compatible external QEMU build is required. This option does not patch guest code or establish a boot result.

Mach-O thread registers describe file metadata, not observed bootloader state. `inspect-macho` decodes CPU type 12 / flavor 1 only when the record has 17 words. Other CPU/flavor combinations are listed as undecoded; at most 1,024 records are accepted across all commands. See [the kernel-entry investigation](22-kernel-entry-contract.md) for format references and the distinction between virtual entry and physical handoff.

## Development conventions

Keep portable C separate from POSIX or frontend code. The C core owns no host files, subprocesses, graphics context or global wall clock. Return explicit statuses, bound every array and check arithmetic before deriving a memory range. Add a test when changing a contract and update the corresponding documentation table.

Keep Python interfaces typed at module boundaries and reject ambiguous input rather than silently coercing it. File-processing commands must never mutate original firmware. New parser support should include malformed, truncated, oversize and wrong-type fixtures made from original synthetic bytes.

Use exact source references for hardware claims. New observations go into a run record with source/build/input identity. Public test fixtures must not contain Apple bytes, extracted assets, private paths or copied firmware logs with confidential data.

## External dependencies

The source-bootstrap script is an explicit network action and is not part of `make test`. The external emulator, host firmware projects and any future graphics dependencies retain their own licenses and build systems. The repository's lock file is an evidence anchor for one source tree; it is not a complete software bill of materials for an emulator binary that has not yet been built.

CI is supplied as a configuration, not claimed as a hosted run. Reproduce it locally and then review the results after placing the repository on a remote. The delivered Git bundle contains local history only; no remote repository has been created or published.
