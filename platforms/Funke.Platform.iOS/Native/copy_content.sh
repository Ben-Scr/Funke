#!/bin/sh
set -eu
bundle="${TARGET_BUILD_DIR:?}/${UNLOCALIZED_RESOURCES_FOLDER_PATH:?}"
/usr/bin/rsync -a --checksum --delete "${PROJECT_DIR:?}/Content/" "$bundle/game/"
# No Managed folder: the game has C# scripting switched off.
rm -rf "$bundle/managed"
if [ -d "$PROJECT_DIR/Managed" ]; then
    /usr/bin/ditto "$PROJECT_DIR/Managed" "$bundle/managed"
fi
