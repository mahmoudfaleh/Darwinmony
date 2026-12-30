#!/bin/sh
# Builds PanVK for Huawei Kirin 990 / Mali-G76 on HarmonyOS 4.2 (kbase JM 11.38).
# Output: build/vulkan.mali.so. Linux only; see docs/kirin990.md for the Docker
# invocation used on macOS and for the matching sysroot/compiler requirement.
#
# Sources (all fetched at fixed revisions):
#   Mesa a379b735 (27.0.0-devel)
#   soulexit/panvk-kirin990: zenithblue's JM series, patches 0001-0084, H42 fixes
#   Droidmony's own Mesa 27 overlay: drivers/mali/kirin990.patch
set -eu
cd "$(dirname "$0")"; H=$PWD; R=$(cd "$H/../.." && pwd); cd "$R"
. tools/env.sh
S=$(cd "${SYSROOT:?set SYSROOT to the sysroot}" && pwd)
W=${MALI_KIRIN_DIR:-$R/build/mali-kirin}
mkdir -p "$W/bin" "$W/lib" "$R/build"

# The Alpine sysroot used for testing (clang20 headers) needs clang 20. Do not
# mix another LLVM's headers with it: clang 23 fails in arm_neon.h.
MALI_CLANG=${MALI_CLANG:-/usr/bin/clang-20}
MALI_CLANGXX=${MALI_CLANGXX:-/usr/bin/clang++-20}
[ -x "$MALI_CLANG" ] && [ -x "$MALI_CLANGXX" ] || {
  echo "missing clang 20: set MALI_CLANG and MALI_CLANGXX to matching compilers" >&2; exit 1; }
export MALI_CLANG MALI_CLANGXX
if [ -z "${LLD:-}" ]; then LLD=$(command -v ld.lld || true); fi
[ -n "$LLD" ] || { echo "missing ld.lld: set LLD" >&2; exit 1; }
: "${OC:=}"
ln -sf "$LLD" "$W/bin/ld.lld"
cp "$R/drivers/mesa/gnuar" "$W/bin/gnuar"; chmod 755 "$W/bin/gnuar"
quiet() { L=$W/$1.log; shift; "$@" > "$L" 2>&1 || { echo "failed: $*" >&2; tail -40 "$L" >&2; exit 1; }; }
fetch() {
  out=$1; url=$2
  [ -s "$out" ] && return 0
  if command -v curl >/dev/null 2>&1; then
    curl -fL --retry 3 --connect-timeout 20 -o "$out.part" "$url" && mv "$out.part" "$out"
  else
    wget -O "$out.part" "$url" && mv "$out.part" "$out"
  fi
}

SOUL_COMMIT=c754a04b12dbe1ba50f825192ed6a70746cd888f
MESA_COMMIT=a379b735aa859a628b6a88783d4eec07b22e061a
fetch "$W/soulexit.tar.gz" "https://github.com/soulexit/panvk-kirin990/archive/$SOUL_COMMIT.tar.gz"
if [ ! -d "$W/soulexit" ]; then
  mkdir -p "$W/soulexit"
  tar -xzf "$W/soulexit.tar.gz" -C "$W/soulexit" --strip-components=1
fi
if [ ! -d "$W/mesa" ]; then
  fetch "$W/mesa.tar.gz" "https://gitlab.freedesktop.org/mesa/mesa/-/archive/$MESA_COMMIT/mesa-$MESA_COMMIT.tar.gz"
  rm -rf "$W/mesa.new"; mkdir "$W/mesa.new"
  tar -xzf "$W/mesa.tar.gz" -C "$W/mesa.new" --strip-components=1
  (cd "$W/mesa.new" && git init -q && git apply --whitespace=nowarn \
     "$W/soulexit/patches/base/zenithblue-jm-v7-series-on-mesa-a379b735.patch")
  for p in "$W/soulexit"/patches/0*.patch; do
    (cd "$W/mesa.new" && git apply --whitespace=nowarn "$p")
  done
  python3 "$W/soulexit/harmony42/apply_atom72.py" \
    "$W/mesa.new/src/panfrost/lib/kmod/kbase_kmod.c"
  python3 "$W/soulexit/harmony42/apply_rotation_compat.py" \
    "$W/mesa.new/src/panfrost/vulkan/panvk_physical_device.c"
  (cd "$W/mesa.new" && git apply --whitespace=nowarn "$H/kirin990.patch")
  mv "$W/mesa.new" "$W/mesa"
fi

HOST_OPTS="-Dbuildtype=release -Dplatforms= -Dgallium-drivers= -Dvulkan-drivers=panfrost -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Degl=disabled -Dglx=disabled -Dgbm=disabled -Dzstd=disabled -Dpanfrost-rust=false -Dpanfrost-disassemble=false -Dgallium-rusticl=false"
JOBS=${JOBS:-2}
if [ ! -x "$W/host/src/panfrost/clc/panfrost_compile" ]; then
  rm -rf "$W/host"
  quiet host-setup meson setup "$W/host" "$W/mesa" $HOST_OPTS \
    -Dllvm=enabled -Dmesa-clc=enabled -Dinstall-mesa-clc=true \
    -Dprecomp-compiler=enabled -Dinstall-precomp-compiler=true
  quiet host ninja -C "$W/host" -j"$JOBS" src/compiler/clc/mesa_clc \
    src/compiler/spirv/vtn_bindgen2 src/panfrost/clc/panfrost_compile
fi
for x in src/compiler/clc/mesa_clc src/compiler/spirv/vtn_bindgen2 src/panfrost/clc/panfrost_compile; do
  ln -sf "$W/host/$x" "$W/bin/$(basename "$x")"
done
export PATH="$W/bin:$PATH"

PKG=pkg-config; PKGDIR=$W/drm/lib/pkgconfig
. "$R/drivers/mesa/cross.sh"
"$MALI_CLANG" -target aarch64-linux-musl -O2 -fPIC -ffreestanding -c "$H/libc.c" -o "$W/lib/libc_more.o"
"$W/bin/gnuar" csr "$W/lib/libcxxshim.a" "$W/lib/cxx.o" "$W/lib/libc_more.o"

DRM=libdrm-2.4.125
if [ ! -f "$PKGDIR/libdrm.pc" ]; then
  if [ ! -d "$W/libdrm" ]; then
    rm -rf "$W/libdrm"
    git clone -q --depth 1 -b "$DRM" https://gitlab.freedesktop.org/mesa/libdrm.git "$W/libdrm"
  fi
  rm -rf "$W/drmout" "$W/drm"
  quiet drm-setup meson setup "$W/drmout" "$W/libdrm" --cross-file "$W/cross.ini" \
    --prefix="$W/drm" --libdir=lib -Dbuildtype=release -Ddefault_library=static \
    -Dintel=disabled -Dradeon=disabled -Damdgpu=disabled -Dnouveau=disabled \
    -Dvmwgfx=disabled -Domap=disabled -Dexynos=disabled -Dfreedreno=disabled \
    -Dtegra=disabled -Dvc4=disabled -Detnaviv=disabled -Dcairo-tests=disabled \
    -Dman-pages=disabled -Dvalgrind=disabled -Dtests=false -Dudev=false
  quiet drm ninja -C "$W/drmout" -j"$JOBS" install
fi

NONE="-Dbuildtype=release -Dplatforms= -Dgallium-drivers= -Dvulkan-drivers=panfrost -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Degl=disabled -Dglx=disabled -Dgbm=disabled -Dzstd=disabled"
if [ ! -f "$W/out/build.ninja" ]; then
  quiet setup meson setup "$W/out" "$W/mesa" --cross-file "$W/cross.ini" \
    --wrap-mode=nodownload $NONE -Db_ndebug=true -Dpanfrost-kmds=kbase \
    -Dpanfrost-rust=false -Dpanfrost-disassemble=false -Dgallium-rusticl=false \
    -Dmesa-clc=system -Dprecomp-compiler=system -Dllvm=disabled \
    -Dshader-cache=enabled -Dshader-cache-max-size=256M -Dzlib=disabled \
    -Dexpat=disabled -Dxmlconfig=disabled -Dlibunwind=disabled \
    -Dvalgrind=disabled -Dbuild-tests=false -Dvideo-codecs= -Dtools= \
    -Dvulkan-icd-dir=x
fi
quiet link ninja -C "$W/out" -j"$JOBS" src/panfrost/vulkan/libvulkan_panfrost.so
cp "$W/out/src/panfrost/vulkan/libvulkan_panfrost.so" "$R/build/vulkan.mali.so"
STRIP=$(command -v llvm-strip 2>/dev/null || ls /usr/lib/llvm*/bin/llvm-strip 2>/dev/null | tail -1 || true)
[ -n "$STRIP" ] && "$STRIP" --strip-unneeded "$R/build/vulkan.mali.so"
NM=$(command -v llvm-nm 2>/dev/null || ls /usr/lib/llvm*/bin/llvm-nm 2>/dev/null | tail -1 || true)
if [ -n "$NM" ] && "$NM" -D --undefined-only "$R/build/vulkan.mali.so" | grep -E ' pthread_(cancel|setcancel)'; then
  echo "error: HarmonyOS C library lacks pthread_cancel/pthread_setcancelstate" >&2
  rm -f "$R/build/vulkan.mali.so"; exit 1
fi
ls -l "$R/build/vulkan.mali.so"
echo "Kirin 990 PanVK build complete: $R/build/vulkan.mali.so"
