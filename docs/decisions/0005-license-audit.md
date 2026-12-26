# ADR 0005: Dependency License Audit (MIT / PHP-3.01 / LGPL-2.1)

## Status
Accepted & Audited (2026-12-26) — Ready for `v1.0.0` (with ongoing check whenever dependencies change).

## Audited Dependencies

| Component | Version / Commit | License | Linking | Status |
|---|---|---|---|---|
| **Triad** | `0.1.0` | MIT | — | OK |
| **quickjs-ng** | `v0.19.0` (`1be9d97`) | MIT | Static | OK |
| **libuv** | `v1.53.0` (`840404c`) | MIT | Static | OK |
| **webview/webview** | `0.12.0` (`3ab4b5d`) | MIT | Static (Windows only) | OK |
| **nlohmann/json** | `v3.12.0` (`55f9368`) | MIT | Header-only | OK |
| **PHP (`php-src`)** | `8.5.14` (`php-8.5.14`) | PHP-3.01 | Shared (Win/Android), Static (iOS) | OK — Clause 3/4 naming & Clause 6 attribution added to `THIRD_PARTY_NOTICES` |
| **SQLite3 amalgamation** | `3.55.0` | Public Domain | Static inside `libphp.so` (Android) / DLL (Win) | OK |
| **AndroidX WebKit** | `1.12.1` | Apache-2.0 | Gradle/AAR (Android only) | OK |
| **`ext/mbstring` (`libmbfl`)** | bundled in `php-8.5.14` | **LGPL-2.1** | **Android:** shared `libphp.so` · **Windows:** not packaged · **iOS:** disabled | OK under LGPL-2.1 §6 (dynamic `libphp.so` only; never statically linked on iOS) |
| **`ext/mbstring` (Oniguruma `mbregex`)** | — | BSD-2-Clause | Disabled (`--disable-mbregex`) | Excluded on all platforms |
| **`ext/pcre` (PCRE2)** | bundled in `php-8.5.14` | BSD-3-Clause | Inside `libphp` | OK — listed in `THIRD_PARTY_NOTICES` |
| **`ext/uri` (`uriparser`)** | bundled in `php-8.5.14` | BSD-3-Clause | Inside `libphp` | OK — listed in `THIRD_PARTY_NOTICES` |
| **`ext/lexbor`** | bundled in `php-8.5.14` | Apache-2.0 | Inside `libphp` | OK — listed in `THIRD_PARTY_NOTICES` |

## Audit Verification Evidence (2026-12-26)
- Verified `php-src-8.5.14/LICENSE` verbatim: PHP License 3.01 Clauses 3, 4 (no `"PHP"` in product/package/CLI names), and 6 (exact acknowledgment `"This product includes PHP software, freely available from <http://www.php.net/software/>".`).
- Verified `php-src-8.5.14/ext/mbstring/libmbfl/LICENSE` is **GNU LGPL v2.1** and `README.md` confirms it has been forked inside `php-src` since October 2017.
- Verified build scripts:
  - `tools/package/windows.ps1` copies only `php8.dll`, `php_sqlite3.dll`, `php_pdo_sqlite.dll` (no `php_mbstring.dll`).
  - `tools/php/android.sh` builds `--enable-embed=shared --enable-mbstring --disable-mbregex` → dynamically linked `libphp.so` (never statically linked).
  - `tools/php/ios.sh` builds `--enable-embed=static --disable-all` without `--enable-mbstring` → `libmbfl` is excluded from static `libphp.a`.

## Ongoing Rules
1. Never enable `--enable-mbstring` on static iOS builds (`tools/php/ios.sh`) without an LGPL-2.1-compliant relinking mechanism or an MIT/BSD replacement.
2. Keep `THIRD_PARTY_NOTICES` shipped in every release archive (`tools/package/windows.ps1` already copies it).
3. Keep `"PHP"` out of the product name (`Triad`), Composer package (`triad/triad`), and CLI (`triad`).
