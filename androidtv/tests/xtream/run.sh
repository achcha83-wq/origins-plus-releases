#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p build
if [[ $(uname) == Darwin ]]; then linker=-Wl,-dead_strip; else linker=-Wl,--gc-sections; fi
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -g -ffunction-sections -fdata-sections \
  -fsanitize=undefined -fno-sanitize-recover=all -Isrc -Ithird_party/cjson -Ithird_party/crypto \
  tests/xtream/test.c src/core/addons.c src/core/logseal.c third_party/cjson/cJSON.c \
  "$linker" -lz -lm -lpthread -o build/xtream_test
build/xtream_test
