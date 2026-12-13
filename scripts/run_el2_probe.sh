#!/bin/sh
# SPDX-License-Identifier: MIT
# Runs the original project probe under SOFTWARE emulation, not hardware acceleration.
set -eu
command -v qemu-system-aarch64 >/dev/null || { echo 'qemu-system-aarch64 is required' >&2; exit 2; }
test -f build/el2-probe/probe.elf || { echo 'Run make baremetal first' >&2; exit 2; }
exec qemu-system-aarch64 -M virt,virtualization=on,secure=off -cpu cortex-a53 \
    -accel tcg -smp 1 -m 128M -display none -serial stdio -monitor none \
    -nic none -kernel build/el2-probe/probe.elf
