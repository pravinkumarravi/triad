#!/usr/bin/env bash
# Cross-compile static libphp (PHP 8.5.14 NTS, Embed SAPI) for iOS 16+ simulator/device (arm64).
# Designed to run on GitHub Actions macOS runners.
set -euo pipefail

PHP_VERSION="8.5.14"
PHP_TAG="php-${PHP_VERSION}"
PHP_TARBALL_URL="https://github.com/php/php-src/archive/refs/tags/${PHP_TAG}.tar.gz"
BUILD_ROOT="${BUILD_ROOT:-$PWD/build-ios}"
IOS_MIN="${IOS_MIN:-16.0}"
OUT_DIR="${OUT_DIR:-$BUILD_ROOT/out}"
TARGET="${1:-sim-arm64}" # sim-arm64 or device-arm64

case "$TARGET" in
  sim-arm64)
    SDK_NAME="iphonesimulator"
    HOST_TRIPLE="aarch64-apple-darwin"
    MIN_FLAG="-mios-simulator-version-min=${IOS_MIN}"
    ;;
  device-arm64)
    SDK_NAME="iphoneos"
    HOST_TRIPLE="aarch64-apple-darwin"
    MIN_FLAG="-miphoneos-version-min=${IOS_MIN}"
    ;;
  *)
    echo "Usage: $0 [sim-arm64|device-arm64]" >&2
    exit 1
    ;;
esac

SDK_PATH="$(xcrun --sdk "$SDK_NAME" --show-sdk-path)"
export CC="$(xcrun --sdk "$SDK_NAME" -f clang)"
export CXX="$(xcrun --sdk "$SDK_NAME" -f clang++)"
export AR="$(xcrun --sdk "$SDK_NAME" -f ar)"
export RANLIB="$(xcrun --sdk "$SDK_NAME" -f ranlib)"
export CFLAGS="-arch arm64 -isysroot ${SDK_PATH} ${MIN_FLAG} -O2 -DPHP_DISABLE_FORK=1"
export CXXFLAGS="$CFLAGS"
export LDFLAGS="-arch arm64 -isysroot ${SDK_PATH} ${MIN_FLAG}"
# Avoid fork/exec/proc_open checks during cross-compile
export ac_cv_func_fork=no
export ac_cv_func_vfork=no
export ac_cv_func_popen=no
export ac_cv_func_system=no

SRC_DIR="$BUILD_ROOT/php-src-${PHP_VERSION}"
PREFIX="$OUT_DIR/${TARGET}"
WORK_DIR="$BUILD_ROOT/work-${TARGET}"
mkdir -p "$BUILD_ROOT" "$PREFIX" "$WORK_DIR"

if [[ ! -d "$SRC_DIR" ]]; then
  echo "Downloading ${PHP_TAG}..."
  curl -fSL "$PHP_TARBALL_URL" -o "$BUILD_ROOT/${PHP_TAG}.tar.gz"
  tar -xzf "$BUILD_ROOT/${PHP_TAG}.tar.gz" -C "$BUILD_ROOT"
  mv "$BUILD_ROOT/php-src-${PHP_TAG}" "$SRC_DIR"
fi

pushd "$SRC_DIR" >/dev/null
if [[ ! -f configure ]]; then
  ./buildconf --force
fi
popd >/dev/null

pushd "$WORK_DIR" >/dev/null
"$SRC_DIR/configure" \
  --host="$HOST_TRIPLE" \
  --prefix="$PREFIX" \
  --enable-embed=static \
  --disable-all \
  --disable-cli \
  --disable-cgi \
  --disable-phpdbg \
  --disable-zts \
  --disable-opcache-jit \
  --without-pcre-jit \
  --disable-posix \
  --disable-pcntl \
  --without-iconv \
  --without-libxml \
  --enable-ctype \
  --enable-filter \
  --enable-tokenizer \
  --enable-static=yes \
  --enable-shared=no

make -j"$(sysctl -n hw.ncpu)"
make install
popd >/dev/null

echo "Static libphp built at: $PREFIX/lib/libphp.a"
ls -lh "$PREFIX/lib/libphp.a"
shasum -a 256 "$PREFIX/lib/libphp.a" | tee "$PREFIX/lib/libphp.a.sha256"
