# Selected historical build source

These 18 scripts are source snapshots from the accepted 3.1.3 and 1.1.4
PinePhone profile chain. They preserve the original build decisions, exact
guards and command sequences behind the most recent daily profiles. The
original generated build directories remain ignored under `work/`.

Each path below this directory matches the script's former relative path
after `work/`. `provenance.json` records both hashes for every copy. One
generated input builder had two owner-specific absolute paths; the archived
copy uses repository-relative paths instead. The N45 trial uses a digest for a legacy guard. Other copies are unchanged.

The scripts are historical records, not a single runnable pipeline. Many
expect an exact old `work/` layout and local firmware-derived parent outputs.
Use the guarded `scripts/build_public_*.py` builders and
`docs/PUBLIC-REPRODUCTION.md` for the public source path and its remaining
gaps. Do not copy Apple firmware, extracted resources, keys, generated
modules, device images or private run data into this directory.

The maintained third-party patch series already lives under
`integrations/*/patches/`; trace `.diff` files in ignored work directories
compare private run output and are not source patches.
