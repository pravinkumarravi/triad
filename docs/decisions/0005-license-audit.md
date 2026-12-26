# ADR 0005: Dependency License Audit (MIT / PHP-3.01 / LGPL Flag)

## Status
Accepted (2026-12-26) — Review required prior to `v1.0.0` public release.

## Audited Dependencies

| Component | Version / Commit | License | Linking | Status / Notes |
|---|---|---|---|---|
| **Triad** | `0.1.0` | MIT | — | OK |
| **quickjs-ng** | `v0.19.0` (`1be9d97`) | MIT | Static | OK |
| **libuv** | `v1.53.0` (`840404c`) | MIT | Static | OK |
| **webview/webview** | `0.12.0` (`3ab4b5d`) | MIT | Static (Windows only) | OK |
| **nlohmann/json** | `v3.12.0` (`55f9368`) | MIT | Header-only | OK |
| **PHP (`php-src`)** | `8.5.14` | PHP-3.01 | Shared (Win/Android), Static (iOS) | Check naming terms before `v1.0.0` |
| **SQLite3** | bundled with PHP | Public Domain | Shared (Win) / Planned (mobile) | OK |
| **`ext/mbstring` (`libmbfl`)** | bundled with PHP | **LGPL-2.1** | Shared (Android `.so`) / Not in iOS Phase 0 | **FLAG: Static linking triggers LGPL-2.1 compliance** |
| **`ext/mbstring` (Oniguruma `mbregex`)** | — | BSD-2-Clause | Disabled (`--disable-mbregex`) | Excluded for v1 |
| **`ext/uri` (`uriparser`) / `ext/lexbor`** | bundled with PHP 8.5 | BSD-3-Clause / Apache-2.0 | Shared/Static inside `libphp` | Include notices in `THIRD_PARTY_NOTICES` |

## Decisions & Action Items Before `v1.0.0`
1. **Product & package naming:** Keep `"PHP"` out of the product name (`Triad`), Composer package (`triad/triad`), and CLI (`triad`).
2. **`libmbfl` (LGPL-2.1) handling:**
   - On Android (`libphp.so` shared library) and Windows (`php8.dll`), dynamic linking keeps LGPL replacement requirements straightforward.
   - On iOS (static `libphp.a`), keep `mbstring` **disabled** unless LGPL compliance (object relinking or alternate MIT/BSD library) is satisfied.
3. **Update `THIRD_PARTY_NOTICES`** to include `uriparser` (BSD-3-Clause) and `lexbor` (Apache-2.0) bundled inside PHP 8.5.
