#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Visible local QEMU demonstration. No phone or block-device access.
set -eu
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
mkdir -p work
while true; do
    demo_dir=$(mktemp -d "$PWD/work/cpu-demo.XXXXXXXX")
    printf '\nAppleHV - bootable CPU diagnostic\n'
    printf 'Running our own ARM code on QEMU Cortex-A53. Serial console only.\n'
    if python3 scripts/run_cpu_tests.py --live --out "$demo_dir/run"; then
        printf '\nHello-world boot and all 7 CPU checks passed.\n'
        printf 'The deliberate unexpected fault was also caught correctly.\n'
        printf 'LEGACY_PPMR=UNDEFINED is the measured compatibility gap.\n'
    else
        printf '\nThe experiment failed; logs are in %s/run.\n' "$demo_dir"
    fi
    printf '\nPress Enter to boot again, or q then Enter to close: '
    read -r reply || break
    [[ -z "$reply" ]] || break
done
