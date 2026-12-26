# ADR 0004: Android Native Build API Level (API 28)

## Status
Accepted (2026-12-26)

## Context
`docs/SPEC.md` originally suggested Android `minSdk 26`. When cross-compiling `libuv v1.53.0` with Android NDK `28.2.13676358`, `third_party/libuv/src/unix/process.c` unconditionally calls `posix_spawn*` APIs introduced in Android API 28 (Android 9).

## Options
1. Patch `third_party/libuv` to avoid `posix_spawn`.
2. Pin an older `libuv` release that supported API 26.
3. Bump Android `minSdk` / `ANDROID_PLATFORM` to `28` (Android 9+).

## Choice
Option 3 (`minSdk = 28`, `ANDROID_PLATFORM=android-28`).

## Reason
Zero patches to upstream `libuv`, keeps the latest stable `libuv v1.53.0`, and matches modern Android/Google Play ecosystem baselines.
