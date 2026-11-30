#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
pj02_tmp="$(mktemp -d)"
trap 'rm -rf "$pj02_tmp"' EXIT
"${CXX:-c++}" -std=c++11 -Wall -Wextra -Werror -pedantic tests/test_core.cpp -o "$pj02_tmp/test_core"
"$pj02_tmp/test_core"
printf '%s\n' 'C++ GNSS / PPS / NTP tests passed'
PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s tests -v
