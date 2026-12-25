#!/bin/bash
# Tests/build.sh: compiles the scripts for both kinds of player (Release and Dist); prints errors and warnings and fails when there is one
cd "$(dirname "$0")/.."; C=0
for K in Release Dist; do O=$(dotnet build SunburnKeys.csproj -c $K -nologo 2>&1) || C=1; echo "$O" | grep -E "error|warning (CS|FNK)" | sed 's/ \[C:.*//; s/.*Scripts.//' | sort -u | head -30; done; exit $C
