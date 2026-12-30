# Use Droidmony's own freestanding Linux runtime. Zig supplies the same
# ELF linker interface as the Android SDK on an Apple silicon host.
mkdir -p cross
cat >cross/darwin-lld <<'LINK'
#!/bin/sh
set -eu
test "$1" = -flavor && test "$2" = gnu || exit 2
shift 2
exec "$ZIG" ld.lld "$@"
LINK
chmod +x cross/darwin-lld
ZIG="$ZIG" LLD="$PWD/cross/darwin-lld" DROIDMONY_IGNORE_LOCAL_ENV=1 sh "$src/../runtime/build.sh"
# Firmware prepared with the release stubs jumps to this address.
test "$(cat "$src/../build/msh.entry")" = 0x2000010000
cp "$src/../build/msh" ram/msh
