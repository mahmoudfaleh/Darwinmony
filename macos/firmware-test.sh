#!/bin/bash
# Compile the upstream shared code without requiring the Android SDK.
set -euo pipefail
cd "$(dirname "$0")/.."
K="${KOTLIN_HOME:?Set KOTLIN_HOME to a Kotlin compiler distribution}"
W="${DROIDMONY_WORK:-$PWD/build/mac}"
mkdir -p "$W"
for path in junit/junit/4.13.2/junit-4.13.2.jar org/hamcrest/hamcrest-core/1.3/hamcrest-core-1.3.jar; do
    test -s "$W/${path##*/}" || curl -fsSL "https://repo.maven.apache.org/maven2/$path" -o "$W/${path##*/}"
done
cp="$K/lib/kotlin-test.jar:$K/lib/kotlin-test-junit.jar:$W/junit-4.13.2.jar:$W/hamcrest-core-1.3.jar"
"$K/bin/kotlinc" shared/src/{commonMain,jvmMain,commonTest,jvmTest}/kotlin/*.kt -cp "$cp" -d "$W/shared-tests.jar"
cp="$W/shared-tests.jar:$K/lib/kotlin-stdlib.jar:$cp"
java -cp "$cp" org.junit.runner.JUnitCore droidmony.Tests NetTest droidmony.UpgradeTest ChipTest droidmony.SignerTest droidmony.LanHttpTest
if [[ ${1:-} == --online ]]; then
    base=https://update.dbankcdn.com/download/data/pub_13/HWHOTA_hota_900_9
    java -cp "$cp" droidmony.TryKt "$base/6e/v3/v8JuxUb2TBejup8P2vgrrQ/full/update_full_base.zip" | tee "$W/phone.txt"
    grep -F 'HBN-AL80 7.0.0.107' "$W/phone.txt"
    java -cp "$cp" droidmony.TryKt "$base/b3/v3/1T3Rl5lJSrmu4ysms3HOZw/full/update_full_base.zip" | tee "$W/desktop.txt"
    grep -F 'HAD-W24 7.0.0.105' "$W/desktop.txt"
fi
