#!/bin/bash

set -euo pipefail

cd "$(dirname "$0")/.."

cmake -B build \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_TOOLCHAIN_FILE=toolchain/stm32f411re.cmake \
  -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build/tests --output-on-failure