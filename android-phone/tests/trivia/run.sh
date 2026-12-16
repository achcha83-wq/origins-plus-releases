#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p build
if [[ $(uname) == Darwin ]]; then linker=-Wl,-dead_strip; else linker=-Wl,--gc-sections; fi
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -g -ffunction-sections -fdata-sections \
  -fsanitize=undefined -fno-sanitize-recover=all -Isrc -Ithird_party/cjson \
  tests/trivia/test.c src/core/addons.c third_party/cjson/cJSON.c \
  "$linker" -lm -o build/trivia_test
build/trivia_test
