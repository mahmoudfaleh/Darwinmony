#!/bin/sh
set -eu
cd "$(dirname "$0")"
: "${BT:?Android build tools directory}" "${ANDROID_JAR:?API 31 android.jar}" "${NDK:?NDK r27c directory}"
out=$(mktemp -d)
echo "Build directory $out"
mkdir -p "$out/lib/arm64-v8a" "$out/classes"
if [ -n "${ECJ:-}" ]; then
    java -jar "$ECJ" -8 -proc:none -bootclasspath "$ANDROID_JAR:$BT/core-lambda-stubs.jar" -d "$out/classes" Check.java Guest.java
else
    javac -source 8 -target 8 -bootclasspath "$ANDROID_JAR:$BT/core-lambda-stubs.jar" -d "$out/classes" Check.java Guest.java
fi
"$BT/d8" --lib "$ANDROID_JAR" --min-api 31 --output "$out" "$out"/classes/org/darwinmony/probe/*.class
"$BT/aapt" package -M AndroidManifest.xml -I "$ANDROID_JAR" -F "$out/base.apk"
cxx="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android31-clang++"
compile(){
    "$cxx" -std=c++17 -O2 -fPIC -shared -fno-exceptions -nostdlib++ -Wl,-z,max-page-size=16384 -s \
      -I../../protocol -I../../drivers -Wl,--no-undefined -fno-sized-deallocation "$@"
}
libs="$out/lib/arm64-v8a"
compile host.cc surface.cc -llog -lnativewindow -laaudio -lmediandk -landroid -o "$libs/libscreen_test.so"
compile ../../drivers/vulkan/malevk-guest.cc -fvisibility=hidden -Wl,-Bsymbolic -o "$libs/libmalevk.so"
compile client.cc -ldl -o "$libs/libguest.so"
compile ../../native/malemony.cc ../../native/malevk/render.cc -landroid -lvulkan -o "$libs/libmalemony.so"
cd "$out"
zip -q base.apk classes.dex lib/arm64-v8a/*.so
"$BT/zipalign" -p 4 base.apk aligned.apk
if [ -n "${PROBE_KEY:-}" ]; then cp "$PROBE_KEY" test.p12; else keytool -genkeypair -keystore test.p12 -storepass android -alias test -keyalg RSA -validity 365 -dname CN=LocalProbe; fi
"$BT/apksigner" sign --ks test.p12 --ks-pass pass:android --out Malemony-v5.apk aligned.apk
"$BT/apksigner" verify --verbose Malemony-v5.apk
"$BT/aapt" dump badging Malemony-v5.apk
