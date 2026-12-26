# ADR 0001: Composer Project Structure & Git Submodules

## Status
Accepted (2026-12-26)

## Context
Triad combines PHP code (CLI, templates, user apps) with C/C++ native dependencies (`quickjs-ng`, `libuv`, `webview/webview`, JSON library) and large cross-compiled `libphp` sources.

## Options
1. Monorepo copying third-party C/C++ sources directly into the repo.
2. CMake `FetchContent` only (downloads at configure time, no Git history tracking).
3. **Composer project (`triad/triad`) + Git submodules in `third_party/` + `deps.lock` for exact versions and binary SHA-256 checksums.**

## Choice
Option 3.
- `composer.json` defines `triad/triad` (MIT, `"type": "project"`) with PSR-4 autoload for `cli/src/`.
- Small/medium native libraries will be tracked as Git submodules under `third_party/` starting in Phase 1, with exact commits mirrored in `deps.lock`.
- `php-src` is fetched by `tools/php/*.sh` into isolated Linux/runner build directories (not `/mnt/c`) pinned to the exact tag/SHA-256 in `deps.lock`.

## Reason
Keeps clones fast on Windows/WSL2, makes dependency updates reviewable as single submodule SHA bumps, ensures offline/reproducible builds, and keeps `"PHP"` out of the package name pending license review.
