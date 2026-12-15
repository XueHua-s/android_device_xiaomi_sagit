#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/sagit-thermal.XXXXXXXX")
trap 'rm -r "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -pedantic \
    -fsanitize=undefined -fno-sanitize-recover=all \
    thermal.cpp thermal_test.cpp -o "$tmp/thermal_test"
"$tmp/thermal_test" "$tmp"
