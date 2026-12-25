#!/bin/bash
# Tests/some.sh <name>[:headless] ...: compiles, then plays up to three scripts at the same time and prints what each of them said
cd "$(dirname "$0")/.." && bash Tests/build.sh || exit 1
T=$(mktemp -d); for A in "$@"; do N=${A%%:*}; bash Tests/run.sh $N ${SECONDS_MAX:-85} $([[ $A == *:headless ]] && echo --headless) > $T/$N.txt 2>&1 & done; wait
for A in "$@"; do echo "== $A"; cut -c1-${WIDTH:-420} $T/${A%%:*}.txt; done; rm -r "$T"
