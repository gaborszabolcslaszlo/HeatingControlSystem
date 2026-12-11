#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
test_build_dir="${TMPDIR:-/tmp}/heating-pid-tests"
mkdir -p "$test_build_dir"
g++ -std=c++11 -g -fsanitize=address,undefined -DUNIT_TESTING \
  '-DlogInfo(...)=((void)0)' '-DlogDebug(...)=((void)0)' \
  '-DlogWarn(...)=((void)0)' '-DlogError(...)=((void)0)' \
  -I tests/native -I src tests/native/pid_manual_control.cpp \
  src/Controllers/pid.cpp src/HeatingSystemElements/pump.cpp \
  -o "$test_build_dir/pid-test"
"$test_build_dir/pid-test"
