#!/bin/bash
# Tests/run.sh <name> [seconds]: plays Tests/<name>.txt in a muted window behind all others, in game time (60 steps a second).
# Prints warnings, errors, the lines of the game and a sheet of the screenshots.
# STEP= (empty) runs in real time, for measuring.
# EXPORT=1 plays Builds/Windows/SunburnKeys.exe instead.
# ENGINE=<folder> takes the Funke-Runtime.exe in that folder. The packages and scripts must be built with the same Funke.
P=$(cd "$(dirname "$0")/.." && pwd -W); R=C:/Users/benso/source/repos/Pending/Index; N=$1
E=${ENGINE:-$R/bin/Dist-windows-x86_64/Funke-Launcher}
RUN=("$E/Funke-Runtime.exe" --project="$P"); [ -z "$EXPORT" ] || RUN=("$P/Builds/Windows/SunburnKeys.exe")
S=$R/bin-int/_agent/run/keys-$N; rm -rf "$S"; mkdir -p "$S"
python "$P/Tests/make.py" $N < "$P/Tests/$N.txt" || exit 1
FUNKE_LOG_FILE="$S/game.log" timeout ${2:-60} "${RUN[@]}" --background --mute ${STEP---fixed-step=60} --prefs-profile=keys-$N --screenshot-dir="$S" --input-script="$P/Tests/Input/$N.json" ${3:-} > /dev/null 2>&1; echo "exit $?"
grep -E "\[(Tell|Probe|Test)\]|\] \[(warn|error|critical)|xception|refused" "$S/game.log" | sed -E 's/^\[([0-9:]+)\] \[APP\] \[info\] \[Script\]/\1/' | cut -c1-260 | head -${LINES_MAX:-80}
ls "$S"/*.png > /dev/null 2>&1 && python "$P/Tests/sheet.py" "$S" "$S/sheet.png"
