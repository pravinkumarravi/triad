# ADR 0006: Build-Time Compiled Views (`#[Action]` / `#[State]`)

## Status
Accepted (2026-12-26)

## Context
Triad supports static HTML + bridge calls, `ob_start()` + `setHtml()`, and `$view->onRequest()`. All three are runtime workarounds:
- Static HTML + bridge forces developers to hand-write DOM update glue.
- `ob_start()` + `setHtml()` delays first paint until PHP boots and replaces whole documents on updates.
- `onRequest()` adds web-server request/response boilerplate and risks leaking raw HTML across the bridge.

Compiling PHP itself to native machine code (e.g., HHVM/PeachPie-style) adds massive complexity, binary bloat, and mobile App Store/JIT constraints while missing the real bottleneck (thread crossings, serialization, and whole-DOM replacement).

## Decision
Compile single-file PHP pages (`app/pages/*.php`) at **build time** (`triad compile`) into four artifacts:
1. `public/index.html` — static HTML shell for instant (`0 ms`) first paint before PHP boots.
2. `public/triad.compiled.js` — safe DOM-patching hydration using `document.createElement` + `textContent` (**never** `innerHTML`).
3. `routes.lock.json` — locked allowlist and parameter schema for every `#[Action]` and `#[State]` handler.
4. `main.php` — generated bootstrap registering all compiled PHP handlers with `$view->bind(...)` and typed argument coercion.

Optional `app.phar` bundling and QuickJS-side `routes.lock.json` enforcement build directly on top of these artifacts.

## Consequences
- Developers write clean single-file PHP pages with `#[Action]`, `#[State]`, `triad:submit`, and `<?php foreach ... ?>`.
- First paint is instant; updates patch only the bound DOM containers safely without `innerHTML`.
- Zero new runtime dependencies: the compiler uses PHP's built-in `token_get_all()`.
