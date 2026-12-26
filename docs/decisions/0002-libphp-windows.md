# ADR 0002: Windows `libphp` Embed Strategy

## Status
Accepted (2026-12-26) — Verified on Windows x64 with VS Community 2026 (MSVC 19.51.36260.0).

## Result
`php-8.5.14-nts-Win32-vs17-x64.zip` ships `php8embed.lib` and `php8.dll` directly alongside `php-devel-pack-8.5.14-nts-Win32-vs17-x64.zip` (`php8.lib` + headers). Compiling a C++17 Embed SAPI host requires `-DENABLE_INTSAFE_SIGNED_FUNCTIONS=1` so Windows SDK `<intsafe.h>` exposes `LongLongAdd`/`LongLongSub`. Output verified:
`Triad Windows libphp feasibility OK: PHP 8.5.14 (embed, NTS)`

## Context
For Phase 0 on Windows (x64), we need the smallest C++17 host embedding PHP 8.5.x NTS via the Embed SAPI (`libphp` / `php8embed.lib`).

## Options
1. Build a StaticPHP embed binary for Windows from `php-src`.
2. Use the official `windows.php.net` PHP 8.5.14 NTS x64 binary package + `devel-pack`.

## Choice
Start by verifying the official `windows.php.net` PHP 8.5.14 NTS x64 + `devel-pack` (fast, zero system installs, exact SHA-256 pinned in `deps.lock`). Evaluate whether `php8embed.lib` is included and usable from C++17/MSVC 2026; record StaticPHP embed feasibility separately if needed.

## Reason
Per working rules: test the riskiest thing first with the smallest possible program, avoid blocking Phase 0 on a long Windows static PHP compile, and never fall behind two failed attempts.
