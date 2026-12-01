#!/bin/sh
# T2.28: proves that the TSan job can fail. Usage: race_canary.sh PROGRAM
output=$(TSAN_OPTIONS=abort_on_error=0 "$1" 2>&1)
code=$?
if [ "$code" -ne 66 ]; then
  echo "race_canary exited with $code, expected 66"
  echo "$output"
  exit 1
fi
case $output in
  *"data race"*) echo "T2.28: the planted race was reported, exit code 66" ;;
  *) echo "exit code 66, but no 'data race' in the output"; exit 1 ;;
esac
