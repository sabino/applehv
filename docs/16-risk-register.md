# 16. Risk register

Ratings below are engineering judgments for prioritization, not statistical probabilities. “High” means the risk can substantially change architecture or scope.

| ID | Risk | Impact | Detection and response |
| --- | --- | --- | --- |
| RISK-01 | AArch32 EL1 unavailable in actual host configuration | High | Measure H0; retain software execution |
| RISK-02 | Legacy privileged semantics cannot be represented faithfully through selected accelerator | High | H1/H2 conformance; no silent fallback or unsupported claims |
| RISK-03 | Firmware preparation differs from upstream assumptions | High | Exact hashes/layout and earliest boot divergence |
| RISK-04 | Incomplete peripheral behavior only appears in newer builds | High | Per-build traces and old-build regression |
| RISK-05 | Display works but graphics path is incomplete | High | Guest-origin frames, renderer declaration and application tests |
| RISK-06 | Bare-metal host-driver scope dominates guest work | High | B0/B2 inventory; retain Linux reference |
| RISK-07 | Upstream success claims are less complete than their headline | Medium | Read detailed limitations and reproduce locally |
| RISK-08 | Old fork fails on modern build environment | Medium | Pin source, capture dependencies, isolate host fixes |
| RISK-09 | Snapshot appears valid but storage generation differs | High | Atomic boundary and interruption tests before feature promotion |
| RISK-10 | Firmware or proprietary assets enter public history | High | Ignore rules, source-only review and repository audit |
| RISK-11 | Guest network exposure or real credentials create unnecessary risk | High | Network off, isolated tests, no production accounts |
| RISK-12 | PMIC, clocks or DMA compromise physical host safety | High | Reviewed board port, conservative policy and staged tests |
| RISK-13 | Licensing is assumed from input availability | High | Keep artifacts external; qualified review before distribution |
| RISK-14 | More profiles are added before one is reproducible | Medium | M1/M2 gate and evidence-backed support matrix |
| RISK-15 | Performance optimizations hide semantic differences | High | Differential tests before benchmarking |
| RISK-16 | Generated specifications contain invented hardware facts | High | Provenance fields, null unknowns and manual review |

## Risk ownership

Each issue that can affect authenticity, host safety or architecture must name a reviewer and an evidence artifact before merge. No owner is assigned automatically in this scaffold. A maintainer should explicitly accept ownership when beginning the task rather than allowing a generated backlog to imply staffing commitments.

## Scope-control decisions

Do not begin modem emulation to make a status bar look complete. Do not implement a new CPU solely to avoid a reference project's build problem. Do not patch a kernel at multiple unexplained locations to compensate for an unknown timer or interrupt model. Each shortcut changes the claim being tested and may make the next version harder rather than easier.

Prefer experiments that distinguish competing explanations. A blank screen can be a missing framebuffer, failed compositor, wrong format, frozen guest or broken host presentation. Collect console progress, guest memory writes and a controlled presentation test before choosing one explanation.

## Unknowns that require external access

This delivery could not validate actual PinePhone execution, KVM access, QEMU guest boot or Apple artifact preparation. Those limitations are recorded as not-run tasks. They are not evidence of impossibility and are not grounds for claiming success by analogy.
