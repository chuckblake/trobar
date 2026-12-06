#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build, then run the tests on the emulator: tests/run_tests.sh [out-dir for WAVs and screens]
set -e
cd "$(dirname "$0")/.."
./fm1 build
exec node tests/run_tests.mjs "$@"
