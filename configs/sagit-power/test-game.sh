#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/sagit-game.XXXXXXXX")
trap 'rm -r "$tmp"' EXIT
# json-c is provided by the Lineage libjson module on device.
pkg-config --exists json-c
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -pedantic \
    -fsanitize=undefined -fno-sanitize-recover=all \
    game.cpp game_test.cpp $(pkg-config --cflags --libs json-c) -o "$tmp/game_test"
"$tmp/game_test"
