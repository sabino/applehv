# Contributing

Start with AGENTS.md and the prioritized backlog. Contributions need a bounded purpose, source provenance for hardware facts, tests and an updated validation boundary.

Run `make test`, a sanitizer build when touching C code, and `python3 scripts/audit_repo.py`. Use synthetic fixtures only. Do not commit firmware or private manifests. Read staged changes before publishing.

For a bug report, include tool versions, a synthetic reproduction where possible, actual output and expected behavior. For a device-model change, include register semantics, evidence source, reset behavior, access-width policy and regression tests. Avoid cosmetic progress that hides unknown hardware behavior.

The scaffold is MIT-licensed. Third-party code keeps its own license and must not be introduced without provenance and a distribution review. The project has no claim of a formal legal clean-room process.
