#!/bin/bash
# Uses the JVM firmware reader shipped in this repository.
set -euo pipefail
cd "$(dirname "$0")"
W=${DROIDMONY_WORK:-$PWD/../build/mac}
stage=${DROIDMONY_STAGE:-/Volumes/DroidmonyBuild}
test -d "$stage" || { echo "Mount the case-sensitive staging volume first." >&2; exit 1; }
case "${1:-}" in
    phone) part=6e/v3/v8JuxUb2TBejup8P2vgrrQ;;
    desktop) part=b3/v3/1T3Rl5lJSrmu4ysms3HOZw;;
    *) echo "Usage: prepare.sh phone|desktop" >&2; exit 2;;
esac
test ! -e "$stage/$1" || { echo "Staging folder already exists." >&2; exit 1; }
test -f "$W/shared-tests.jar" || bash firmware-test.sh
clang++ -std=c++20 -O2 -DMAIN -o "$W/image" ../native/image.cc
unzip -p "$W/droidmony-0.2.0.apk" assets/msh.bin >"$W/msh.bin"
java -Xmx1g -cp "$W/shared-tests.jar:$KOTLIN_HOME/lib/kotlin-stdlib.jar" droidmony.TryKt \
 "https://update.dbankcdn.com/download/data/pub_13/HWHOTA_hota_900_9/$part/full/update_full_base.zip" \
 "$W/image" "$W/msh.bin" "$stage/$1"
bash image.sh "$1"
