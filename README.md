# Triad

Open-source cross-platform desktop and mobile app framework powered by **PHP 8.5**, **QuickJS-NG + libuv**, and **system WebViews**.

> **Status:** Early alpha (`v0.1.0`). Windows, Android (`x86_64` & `arm64-v8a`), and iOS (`sim-arm64` library & bridge in CI) are building and verified through Phase 5.

## Architecture

```
UI: system WebView (HTML/CSS/JS + triad.js)
              |  one bridge: request / response / event
C++17 core: platform adapter, origin check, message bus
              |
Runtime thread: QuickJS-NG router + libuv   <- app/bridge.js
        /                          \
PHP thread (libphp 8.5 NTS)   Compiled-in device plugins
  app/main.php                  (C++ / Kotlin / Swift)
```

- **Main thread:** UI only (never blocks on PHP or JS).
- **Runtime thread:** QuickJS-NG + libuv (`uv_async_send` wake, `JS_ExecutePendingJob` drained after every callback).
- **PHP thread:** Embed SAPI (`libphp` NTS), `WebView` native class registered via `MINIT` with arginfo generated from `php-ext/webview.stub.php`.
- **No TCP port:** `https://app.example/` on Windows/Android, `app://local/` on iOS.

## Quick Start (Windows)

```powershell
git clone --recursive https://github.com/pravinkumarravi/triad.git
cd triad
php bin/triad doctor
```

## Example App

```php
<?php // app/main.php
$view = new WebView('Demo', 900, 600, debug: true);
$view->bind('greet', fn(array $args) => 'Hello, ' . ($args['name'] ?? 'World'))
     ->load('index.html')
     ->run();
```

```html
<button data-call="php.greet" data-args='{"name":"Asha"}' data-into="#out">Greet</button>
<p id="out"></p>
```

## License

MIT License — see [LICENSE](LICENSE). See [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES) for pinned dependencies and LGPL audit notes (`ext/mbstring` / `libmbfl`).
