#!/bin/sh
# Builds that must stop with a given compiler message:
#   *_standalone   lines without stand-alone support -> the CubeMX-mode hint
#   f411_no_dac    vr::AnalogOut on a chip without a DAC -> the static_assert
# Usage: ./expect_fail.sh [env ...]   (default: all of them)
cd "$(dirname "$0")" || exit 2
expected() {
  case "$1" in
    *_standalone) echo "use CubeMX mode: set custom_verino_pins = ioc" ;;
    f411_no_dac) echo "vr::AnalogOut: this chip has no DAC" ;;
  esac
}
envs=${*:-"$(grep -o 'env:[a-z0-9_]*_standalone' platformio.ini | cut -d: -f2) f411_no_dac"}
status=0
for e in $envs; do
  want=$(expected "$e")
  out=$(pio run -e "$e" 2>&1)
  if [ $? -eq 0 ]; then
    echo "FAIL $e: built, expected: $want"; status=1
  elif echo "$out" | grep -qF "$want"; then
    echo "ok   $e: stops with \"$want\""
  else
    echo "FAIL $e: failed for another reason"; echo "$out" | grep -E "error" | head -5; status=1
  fi
done
exit $status
