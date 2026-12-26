# ADR 0003: Disable PHP 8.5 OPcache Shared Memory on Mobile Embed Hosts

## Status
Accepted (2026-12-26) — Verified on Android 16 (`x86_64`) emulator.

## Context
In PHP 8.5, OPcache is compiled directly into Zend (`ZendAccelerator.c`). Inside an Android app sandbox, `zend_shared_alloc_startup()` fails to allocate shared memory and calls `zend_accel_error_noreturn()`, which invokes `exit()` and tears down ART (`FORTIFY: pthread_mutex_lock called on a destroyed mutex` in `RenderThread`).

## Options
1. Patch `php-src` to bypass `accel_post_startup` on Android/iOS.
2. Set `opcache.enable=0` in `php_embed_module.ini_entries` during SAPI initialization.

## Choice
Option 2 (`opcache.enable=0` in `php_embed_module.ini_entries`). On iOS, OPcache/JIT is already disallowed by platform policy, so `opcache.enable=0` should be applied on both mobile targets.

## Reason
Zero patches to `php-src`, verified in 11 ms startup-to-shutdown inside an Android APK:
`Java JNI received: Triad Android JNI OK: PHP 8.5.14 (embed, NTS)`.
