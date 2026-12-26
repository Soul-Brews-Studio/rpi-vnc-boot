#!/usr/bin/env bash
# Runs in the tool box: ./build test
set -uo pipefail
t=$(mktemp -d) failed=0
/lab/tools/compile.sh /work/build/arm64 > /dev/null || exit 1
gcc="gcc -std=gnu17 -O2 -g -Wall -Wextra -Wno-format-truncation -fsanitize=address,undefined -fno-sanitize-recover=all -D_GNU_SOURCE"
for one in scale find; do
  ( $gcc -o "$t/$one" "/lab/test/$one.c" -lm && "$t/$one" ) > "$t/$one.log" 2>&1 &
  eval "$one=$!"
done
/lab/test/config.sh > "$t/config.log" 2>&1 & config=$!
for one in scale find config; do
  wait "${!one}" || failed=1
  echo "== $one"; cat "$t/$one.log"
done
grep -q '^FAILED' "$t"/*.log && failed=1
echo; [ $failed = 0 ] && echo "all tests passed: $(cat "$t"/*.log | grep -c '^ok')" || echo "SOME TESTS FAILED"
rm -r "$t"
exit $failed
