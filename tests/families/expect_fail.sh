#!/bin/sh
# Stand-alone builds on lines without stand-alone support must stop with the CubeMX hint.
# Usage: ./expect_fail.sh [env ...]   (default: every *_standalone env)
cd "$(dirname "$0")" || exit 2
envs=${*:-$(grep -o 'env:[a-z0-9_]*_standalone' platformio.ini | cut -d: -f2)}
status=0
for e in $envs; do
  out=$(pio run -e "$e" 2>&1)
  if [ $? -eq 0 ]; then
    echo "FAIL $e: built, expected the stand-alone #error"; status=1
  elif echo "$out" | grep -q "use CubeMX mode: set custom_verino_pins = ioc"; then
    echo "ok   $e: stops with the CubeMX-mode hint"
  else
    echo "FAIL $e: failed for another reason"; echo "$out" | grep -E "error" | head -5; status=1
  fi
done
exit $status
