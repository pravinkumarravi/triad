#!/usr/bin/env bash
# Cross-compile libphp (PHP 8.5.14 NTS, Embed SAPI) for Android inside WSL2.
# Keep sources inside the Linux filesystem (e.g. ~/triad-build), NOT /mnt/c.
set -euo pipefail

PHP_VERSION="8.5.14"
PHP_TAG="php-${PHP_VERSION}"
PHP_TARBALL_URL="https://github.com/php/php-src/archive/refs/tags/${PHP_TAG}.tar.gz"
BUILD_ROOT="${BUILD_ROOT:-$HOME/triad-build}"
ANDROID_API="${ANDROID_API:-26}"
NDK_HOME="${ANDROID_NDK_HOME:-$HOME/android-ndk-r28c}"
OUT_DIR="${OUT_DIR:-$BUILD_ROOT/out/android}"
JOBS="${JOBS:-$(nproc)}"

ABI="${1:-x86_64}"
case "$ABI" in
  arm64-v8a)
    TARGET_TRIPLE="aarch64-linux-android"
    CONFIGURE_HOST="aarch64-linux-android"
    ;;
  x86_64)
    TARGET_TRIPLE="x86_64-linux-android"
    CONFIGURE_HOST="x86_64-linux-android"
    ;;
  *)
    echo "Usage: $0 [arm64-v8a|x86_64]" >&2
    exit 1
    ;;
esac

if [[ ! -d "$NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64" ]]; then
  echo "Android NDK not found at $NDK_HOME" >&2
  echo "Set ANDROID_NDK_HOME to your Linux NDK r28+ directory." >&2
  exit 1
fi

TOOLCHAIN="$NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64"
export PATH="$TOOLCHAIN/bin:$PATH"
export CC="${TARGET_TRIPLE}${ANDROID_API}-clang"
export CXX="${TARGET_TRIPLE}${ANDROID_API}-clang++"
export AR="llvm-ar"
export RANLIB="llvm-ranlib"
export STRIP="llvm-strip"
export LD="ld.lld"

# 16 KB page alignment required for Android 15+ / Google Play
PAGE_ALIGN_LDFLAGS="-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384"
export CFLAGS="-O2 -fPIC"
export CXXFLAGS="$CFLAGS"
export LDFLAGS="$PAGE_ALIGN_LDFLAGS"

# Bionic does not implement glibc's res_n* / struct __res_state APIs
export ac_cv_func_res_nsearch=no
export ac_cv_func_res_ninit=no
export ac_cv_func_res_nclose=no
export ac_cv_func_res_search=no
export ac_cv_func_dn_skipname=no
export ac_cv_func_dn_expand=no
export ac_cv_func_dn_comp=no
export ac_cv_header_resolv_h=no

SRC_DIR="$BUILD_ROOT/php-src-${PHP_VERSION}"
PREFIX="$OUT_DIR/${ABI}"
mkdir -p "$BUILD_ROOT" "$PREFIX"

if [[ ! -d "$SRC_DIR" ]]; then
  echo "Downloading ${PHP_TAG} into ${BUILD_ROOT}..."
  curl -fSL "$PHP_TARBALL_URL" -o "$BUILD_ROOT/${PHP_TAG}.tar.gz"
  tar -xzf "$BUILD_ROOT/${PHP_TAG}.tar.gz" -C "$BUILD_ROOT"
  mv "$BUILD_ROOT/php-src-${PHP_TAG}" "$SRC_DIR"
fi

WORK_DIR="$BUILD_ROOT/build-android-${ABI}"
rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR"

# Android Bionic removed getdtablesize() from unistd.h; use sysconf(_SC_OPEN_MAX)
sed -i 's|dtablesize = getdtablesize();|dtablesize = (int)sysconf(_SC_OPEN_MAX);|' "$SRC_DIR/ext/standard/php_fopen_wrapper.c"

pushd "$SRC_DIR" >/dev/null
if [[ ! -f configure ]]; then
  ./buildconf --force
fi
popd >/dev/null

pushd "$WORK_DIR" >/dev/null
"$SRC_DIR/configure" \
  --host="$CONFIGURE_HOST" \
  --prefix="$PREFIX" \
  --enable-embed=shared \
  --disable-all \
  --disable-cli \
  --disable-cgi \
  --disable-phpdbg \
  --disable-zts \
  --disable-opcache-jit \
  --without-iconv \
  --without-libxml \
  --disable-dom \
  --disable-simplexml \
  --disable-xml \
  --disable-xmlreader \
  --disable-xmlwriter \
  --enable-ctype \
  --enable-filter \
  --enable-tokenizer \
  --enable-mbstring \
  --disable-mbregex \
  --without-sqlite3 \
  --without-pdo-sqlite \
  --enable-static=no \
  --enable-shared=yes

# Android Bionic does not expose glibc's res_n* / struct __res_state APIs.
# PHP's PHP_CHECK_FUNC_LIB may still define these even with ac_cv_header_resolv_h=no.
sed -i -E \
  -e 's|^#define HAVE_DN_EXPAND 1$|/* #undef HAVE_DN_EXPAND */|' \
  -e 's|^#define HAVE_DN_SKIPNAME 1$|/* #undef HAVE_DN_SKIPNAME */|' \
  -e 's|^#define HAVE_RES_NSEARCH 1$|/* #undef HAVE_RES_NSEARCH */|' \
  -e 's|^#define HAVE_RES_SEARCH 1$|/* #undef HAVE_RES_SEARCH */|' \
  main/php_config.h

make -j"$JOBS"
make install
popd >/dev/null

echo "=== Verifying 16 KB page alignment ==="
LIBPHP="$(find "$PREFIX" -name 'libphp*.so' | head -n 1)"
if [[ -z "$LIBPHP" ]]; then
  echo "ERROR: libphp*.so not found in $PREFIX" >&2
  exit 1
fi
llvm-readobj --program-headers "$LIBPHP" | grep -E "Type|Alignment" | head -n 30
sha256sum "$LIBPHP" | tee "${LIBPHP}.sha256"
echo "Done: $LIBPHP"
