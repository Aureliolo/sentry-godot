#!/usr/bin/env bash
# Builds the Linux x86_64 addon (editor and template_release) with zig for an old glibc.
# Run on any x86_64 Linux with scons, cmake, git, binutils and the curl and zlib headers.
set -euo pipefail

ZIG_VERSION=0.17.1
ZIG_SHA256=3581863e3cbcfd0fce0efc682ce7e9e93da96668a977791d356a26d2a7e9b17a
GLIBC=2.31
JOBS=${JOBS:-6}
BUILD=${BUILD:-/var/tmp/sentry-build}
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)

mkdir -p "$BUILD/shim" "$BUILD/stub/include/curl"
zig_name=zig-x86_64-linux-$ZIG_VERSION
if [ ! -x "$BUILD/$zig_name/zig" ]; then
    curl -fsSL -o "$BUILD/$zig_name.tar.xz" "https://ziglang.org/download/$ZIG_VERSION/$zig_name.tar.xz"
    echo "$ZIG_SHA256  $BUILD/$zig_name.tar.xz" | sha256sum -c -
    tar -C "$BUILD" -xf "$BUILD/$zig_name.tar.xz"
fi
export ZIG="$BUILD/$zig_name/zig"
export ZIG_GLOBAL_CACHE_DIR="$BUILD/zig-cache" ZIG_LOCAL_CACHE_DIR="$BUILD/zig-cache"
STUB="$BUILD/stub"
TARGET=x86_64-linux-gnu.$GLIBC

# zig rejects or ignores some GCC flags, and drops debug info and the build id unless asked at link.
for pair in gcc:cc cc:cc g++:c++ c++:c++; do
    cat > "$BUILD/shim/${pair%:*}" <<SHIM
#!/bin/sh
link=1
prev=
for a; do
    shift
    case "\$a" in
        -march=x86-64|-m64|-static-libgcc|-static-libstdc++|-fno-gnu-unique) continue ;;
        -c|-S|-E) link=0 ;;
        # zig takes SCons' .os objects only under a name it knows.
        # zig puts LLVM's libunwind in place of a -lunwind, not sentry-native's.
        -lunwind) a="$ROOT/modules/sentry-native/install/lib/libunwind.a" ;;
        *.os) [ "\$prev" = -o ] || { ln -f "\$a" "\$a.o"; a="\$a.o"; } ;;
    esac
    prev="\$a"
    set -- "\$@" "\$a"
done
[ \$link = 0 ] || set -- "\$@" -g -Wl,--build-id=sha1 -Wl,-z,defs -L"$STUB"
export ZIG_GLOBAL_CACHE_DIR="$ZIG_GLOBAL_CACHE_DIR" ZIG_LOCAL_CACHE_DIR="$ZIG_LOCAL_CACHE_DIR"
exec "$ZIG" ${pair#*:} -target "$TARGET" -fno-sanitize=undefined "\$@"
SHIM
    chmod +x "$BUILD/shim/${pair%:*}"
done

# libcurl and zlib are the player's own. These stand-ins only give the linker their names, so
# nothing of the build machine's glibc or symbol versions reaches the binaries.
cp /usr/include/curl/*.h "$STUB/include/curl/"
cp /usr/include/z*.h "$STUB/include/"
stub() {
    local lib=$1 soname=$2
    shift 2
    printf 'void %s(void) {}\n' "$@" > "$STUB/$lib.c"
    "$ZIG" cc -target "$TARGET" -fno-sanitize=undefined -fno-builtin -shared -Wl,-soname,"$soname" \
        -o "$STUB/$lib.so" "$STUB/$lib.c"
}
stub libcurl libcurl.so.4 curl_easy_cleanup curl_easy_getinfo curl_easy_init curl_easy_perform \
    curl_easy_reset curl_easy_setopt curl_easy_strerror curl_global_cleanup curl_global_init \
    curl_slist_append curl_slist_free_all curl_version_info curl_easy_escape curl_free curl_version
stub libz libz.so.1 deflate deflateEnd deflateInit_ deflateInit2_ inflate inflateEnd inflateInit_ \
    inflateInit2_ zError crc32

cat > "$BUILD/toolchain.cmake" <<CMAKE
set(CURL_NO_CURL_CMAKE ON)
set(CURL_INCLUDE_DIR "$STUB/include")
set(CURL_LIBRARY "$STUB/libcurl.so")
set(ZLIB_INCLUDE_DIR "$STUB/include")
set(ZLIB_LIBRARY "$STUB/libz.so")
CMAKE

export PATH="$BUILD/shim:$PATH" CC="$BUILD/shim/gcc" CXX="$BUILD/shim/g++"
export CMAKE_TOOLCHAIN_FILE="$BUILD/toolchain.cmake"
cd "$ROOT"
for target in editor template_release; do
    scons platform=linux arch=x86_64 target=$target debug_symbols=yes -j"$JOBS"
done
