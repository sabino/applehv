# 14. Test strategy and evidence model

## Test layers

**L0: contract tests.** Exercise pure bus behavior, time ordering, synthetic registers, IRQ state and bounds. These tests run without firmware and make no CPU emulation claim.

**L1: tooling tests.** Verify parser limits, non-extraction, manifests, work-directory isolation, explicit command construction and trace comparison. Synthetic files and a fake executable ensure that the public suite contains no Apple material and cannot accidentally launch an emulator.

**L2: original CPU conformance guests.** Future tests exercise documented ARM behavior under software and acceleration engines. Expected state must be derived from reviewed manuals and checked independently. These tests do not exist in version 0.1.0.

**L3: reference guest integration.** An authorized firmware experiment records boot stages, guest-originated display and input response. Every source, binary, artifact and modification is identified. Only this layer can establish that a specific Apple build boots under a particular implementation.

**L4: physical host validation.** Measures real PinePhone boot, exception-level state, recovery, display/input and safe storage/power behavior. Emulator output is not a substitute for this layer.

## Result vocabulary

A test report distinguishes `pass`, `fail`, `not-run`, `not-applicable` and `blocked`. Unknown capability is not encoded as false support. A compile result is not a run result. An upstream screenshot remains `upstream-reported` until reproduced with local evidence.

For each run, preserve: source commit and dirty diff hash, build configuration, compiler versions, binary hash, host capability report, guest inputs, experiment profile, time policy, stop budget, logs and observable acceptance outputs. Record wall-clock and guest-clock time separately.

## Baseline procedure

Run the synthetic lab twice and compare JSONL output. A matching result checks deterministic observable lab operations. For a real guest, first identify stable comparison points such as kernel entry, root mount, first guest frame and a completed input gesture. Avoid comparing unbounded console logs whose host timing is intentionally nondeterministic without documenting a normalization policy.

The implemented comparator compares whole parsed JSON objects, preserving field values. It does not ignore timestamps, reorder records or apply tolerance. A first-difference report identifies where to investigate; it does not identify the underlying cause automatically.

## Functional guest acceptance

A boot acceptance record must show progress beyond a logo. Minimum evidence is a guest console reaching userspace, pixels originating from the guest, and one controlled input whose response differs from a no-input control. Distinguish a locked/activation screen, home screen, functioning application and durable state change.

For persistence, use an explicit guest action, a clean shutdown or documented crash scenario, and an independent reopen test on a work image. Do not describe repeated booting of an unchanged original image as persistence.

## Performance experiments

Keep correctness and performance builds separate. Record instrumentation overhead and use repeated comparable runs. Report medians and worst observed stalls as well as means where useful; do not infer a statistical guarantee from a handful of experiments.

Recommended metrics are time to kernel/userspace/first frame, changed guest frames, presented host frames, input latency, longest unchanged interval, CPU utilization, peak memory, storage I/O and physical power/thermal observations where measurable. Instruction counts and translated-block hit rates help diagnosis but do not establish usability by themselves.

## CI policy

Public CI runs only L0/L1, repository audits and the optional freestanding cross-build. It must not download firmware, request secrets, access physical hardware or promote candidate firmware profiles automatically. Exact hosted runner versions and dependency changes can affect repeatability; record them when results are produced.

Contributions touching a register model require reset, legal/illegal access and side-effect tests. Changes touching snapshots or storage require interruption tests. Acceleration changes require reference comparisons and an explicit unsupported-behavior inventory before performance claims are accepted.
