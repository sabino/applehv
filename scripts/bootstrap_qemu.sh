#!/bin/sh
# SPDX-License-Identifier: MIT
# Explicit network operation: obtains pinned upstream source and replays the
# separately licensed integration patches. Never downloads firmware.
# Run from repository root; refuses an existing vendor/qemu-ios checkout.
set -eu
exec python3 scripts/external_source.py clone qemu-ios
