#!/bin/sh
set -eu
root="$NDK/sources/third_party/shaderc/third_party/spirv-tools"
"$NDK/ndk-build" -j4 NDK_PROJECT_PATH=null APP_BUILD_SCRIPT="$root/Android.mk" \
    APP_ABI=arm64-v8a APP_PLATFORM=android-31 APP_STL=c++_static NDK_LIBS_OUT="$1/lib" NDK_OUT="$1" SPIRV-Tools
