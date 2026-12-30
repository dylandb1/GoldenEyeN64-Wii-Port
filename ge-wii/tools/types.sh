#!/bin/bash
# Looks for functions and variables that two files describe differently, such as a function that returns
# a float while the caller expects an integer. Result: build/types.log
bash "$(dirname "$0")/mk.sh" types 0
cd "$(dirname "$0")/.." && cp build/mk.log build/types.log
grep -E 'error:|warning:' build/types.log | grep -v 'globalDL_\|eabi-gcc' | cut -c1-200
