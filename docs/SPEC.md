# Project: Triad (phpnative), an open-source PHP + QuickJS app framework

## Your first task (planning only)
1. Create `AGENTS.md` in the repo root containing the "Rules" section below, word for word.
2. Save this whole brief as `docs/SPEC.md`.
3. Produce an implementation plan and task list for Phase 0 and Phase 1, with risks and open questions.
4. STOP and wait for my approval. Write no framework code yet.

---

## Rules

### Working rules
- The host is Windows with PowerShell. Linux build scripts run in WSL2. There is no Mac: iOS is built and tested only in GitHub Actions.
- Test the riskiest thing first, with the smallest possible program.
- Never say something works without showing the command and its output. Otherwise label it NOT VERIFIED.
- No stubs that pretend to succeed.
- Check upstream docs and headers before using an API. Do not rely on memory.
- Pin every dependency to an exact tag or commit in `deps.lock`.
- Record significant decisions in `docs/decisions/` (options, choice, reason).
- After two failed attempts at the same problem, stop and report.
- Ask before installing system-wide tools. Stop at the end of every phase for review.

### Architecture and threading rules
- Every UI call goes UI -> C++ core -> QuickJS router -> PHP or device plugin. No side channels.
- Main thread: UI only. It never blocks waiting for PHP or JS.
- PHP thread: the only thread that touches libphp. Use an NTS build for v1.
- Runtime thread: the only thread that touches QuickJS and libuv. It never blocks.
- Threads communicate only through thread-safe queues. Wake them with `uv_async_send` (runtime), a condition variable (PHP), and `webview_dispatch` / `Handler.post` / `DispatchQueue.main` (UI).
- Every request has an id and a timeout.
- A native thread must attach to the JVM before calling Java.

### Security rules
- The bridge is available only to the app's own origin. External links open in the system browser.
- Only registered routes, bound PHP handlers and enabled plugin methods are callable. Validate all arguments.
- Ship a default Content-Security-Policy. Never insert bridge results as HTML.
- In PHP, disable `exec, shell_exec, system, passthru, proc_open, popen, dl`. Restrict `open_basedir` to the app and data directories.
- App code is read-only; user data goes in the per-user data directory.
- Apps never download and execute code at runtime.

### Open-source rules
- MIT license. Keep `THIRD_PARTY_NOTICES` current.
- Audit the license of everything statically linked and flag LGPL/GPL code (PHP's mbstring bundles LGPL code).
- Keep "PHP" out of the product, package and CLI names until PHP's license terms on naming are checked.
- Never commit keys or certificates. Signing jobs never run on pull requests from forks.

---

## 1. Goal
A developer writes PHP (app logic), HTML/CSS/JS (UI) and optional glue JavaScript, then builds for Windows, Android and iOS from one codebase.

## 2. Fixed stack
- C++17 core with a C ABI, CMake + Ninja
- PHP 8.5.x (latest patch) through the Embed SAPI (`libphp`)
- quickjs-ng + libuv: the glue layer between UI, PHP and device libraries
- `webview/webview` for Windows ONLY. It does not support Android or iOS.
- Android: Kotlin shell + `android.webkit.WebView` + JNI
- iOS: Swift shell + Objective-C++ bridge + `WKWebView`

## 3. Architecture

```
 UI: system WebView (HTML/CSS/JS + triad.js)
              |  one bridge: request / response / event
 C++ core: platform adapter, origin check, message bus
              |
 Runtime thread: QuickJS router + libuv     <- app/bridge.js
        /                          \
 PHP thread (libphp)         Device plugins (C++ / Kotlin / Swift)
   app/main.php
```

- `IPlatformView` is the only platform-specific UI interface: create, set title, set size, navigate, eval, inject script, dispatch, serve request, close.
- Shared code never includes a platform header.
- Message envelope (JSON): `{id, from, to, kind: request|response|event, method, payload, error}`.

## 4. Glue layer (QuickJS router)
Default routes need no configuration:
- `php.<name>` calls the handler registered with `$view->bind(name)`.
- `device.<plugin>.<method>` calls a plugin enabled in `triad.json`.

`triad.js` in the page maps buttons and forms declaratively:

```html
<button data-call="php.greet" data-args='{"name":"Asha"}' data-into="#out">Greet</button>
<button data-call="importPhoto" data-into="#out">Import photo</button>
<p id="out"></p>
```

A form with `data-call` sends its fields as arguments. `data-into` sets `textContent`. Scripts can also use `await triad.invoke(method, args)` and `triad.on(event, fn)`.

Optional `app/bridge.js` runs in QuickJS and combines device features with PHP:

```js
import { route, php, device, ui } from 'triad';

route('importPhoto', async () => {
  const file = await device.filePicker.open({ type: 'image' });
  return php.savePhoto({ path: file.path });
});

device.on('network.change', (state) => ui.emit('network', state));
```

- Page scripts cannot change routes or permissions.
- Drain `JS_ExecutePendingJob` after every libuv callback.
- It is not Node.js; do not promise npm compatibility.
- Binary data travels as a file path or in-app URL, never base64 in JSON.

## 5. Device plugins

```
plugins/<name>/
  plugin.json    methods, events, argument types, permissions per platform
  windows/  android/  ios/
```

- One C++ interface: async `invoke(method, json)` and `emit(event, json)`.
- Plugins are compiled in at build time. No runtime loading of native libraries, no FFI.
- Third-party native libraries are wrapped the same way.
- v1: deviceInfo, clipboard, dialog, filePicker, openUrl, notification. Later: camera, geolocation.

## 6. PHP API: the `WebView` class
A native extension compiled into the host, with arginfo generated from a `.stub.php` file, registered through the SAPI module startup hook.

```php
final class WebView {
    public const SIZE_NONE = 0, SIZE_MIN = 1, SIZE_MAX = 2, SIZE_FIXED = 3;

    public function __construct(string $title = '', int $width = 1024, int $height = 768, bool $debug = false);
    public function setTitle(string $title): static;
    public function getTitle(): string;
    public function setSize(int $width, int $height, int $hint = self::SIZE_NONE): static;
    public function load(string $asset): static;
    public function navigate(string $url): static;
    public function setHtml(string $html): static;
    public function eval(string $js): void;
    public function bind(string $name, callable $handler): static;
    public function unbind(string $name): void;
    public function onRequest(callable $handler): static; // dynamic pages
    public function on(string $event, callable $handler): static; // ready, pause, resume, back, close
    public function emit(string $event, mixed $data = null): void;
    public function run(): void;   // pumps the PHP queue until close
    public function close(): void;
    public static function platform(): string;
    public static function supports(string $capability): bool;
}
```

```php
<?php // app/main.php
$view = new WebView('Demo', 900, 600, debug: true);
$view->bind('greet', fn(array $args) => "Hello, {$args['name']}")
     ->load('index.html')
     ->run();
```

- v1 has one window; design so more can be added.
- `run()` blocks only the PHP thread.
- On mobile, `setSize` does nothing and `supports('resize')` is false.
- A PHP fatal error or `exit()` must not kill the app: catch the bailout, log it, show an error page, restart the PHP request.

## 7. Serving app content (no TCP port)
- Windows: `https://app.example/`, intercepted with WebView2 `WebResourceRequested` (get the controller through `webview_get_native_handle`).
- Android: the same origin through `shouldInterceptRequest`. It cannot read POST bodies, so non-GET requests go over the bridge. Use `addWebMessageListener` for the bridge.
- iOS: `app://local/` through `WKURLSchemeHandler`; bridge through `WKScriptMessageHandlerWithReply`.
- App code uses relative URLs.

## 8. Build environment
- Windows: Visual Studio Build Tools (C++), CMake, Ninja, Git, Android Studio + NDK, WSL2 Ubuntu, GitHub CLI. `triad doctor` checks them.
- libphp for Windows: try a StaticPHP embed build; fall back to the official PHP development package.
- libphp for Android: cross-compile inside WSL2 with `tools/php/android.sh` (keep the sources in the Linux file system, not `/mnt/c`). StaticPHP does not support Android or iOS.
- libphp for iOS: `tools/php/ios.sh` on a GitHub Actions macOS runner. Cache the builds. CI runs a simulator smoke test and uploads logs and screenshots.
- Real iPhone testing: CI signs with an App Store Connect API key and uploads to TestFlight (needs an Apple Developer Program membership).
- Study NativePHP Mobile and lyrixx/nativella for cross-compile recipes; check licenses and keep notices for anything reused.
- App developers never compile PHP: CI publishes prebuilt libphp for each target with SHA-256 checksums, and the CLI downloads and verifies them.
- v1 PHP extensions: json, ctype, filter, tokenizer, mbstring (without mbregex), sqlite3, pdo_sqlite. OpenSSL and curl come later.

## 9. Platform requirements
- Windows 10 1809+ and 11, x64. Detect a missing WebView2 Runtime and show a clear message.
- Android: minSdk 26; arm64-v8a and x86_64; NDK r28+; verify every `.so` is 16 KB page aligned. Extract PHP files from assets on first run and after upgrades. The runtime survives Activity recreation. Check the current Google Play target API requirement.
- iOS 16+; device and simulator arm64; static libraries as XCFrameworks; PHP JIT disabled; no fork/exec. Check the current App Store SDK requirement.

## 10. Repository layout

```
core/  php-ext/  runtime/  plugins/
platform/{windows,android,ios}/
js-sdk/          triad.js
cli/             written in PHP: new, doctor, dev, build
templates/hello/ triad.json, app/main.php, app/bridge.js, app/public/
.github/workflows/  tools/  tests/  docs/
README.md  LICENSE  THIRD_PARTY_NOTICES  CONTRIBUTING.md  CODE_OF_CONDUCT.md  SECURITY.md
```

## 11. Phases and acceptance criteria

**Phase 0, feasibility.** `libphp` prints its version from a C++ host on Windows, on an Android emulator through JNI, and on an iOS simulator in GitHub Actions. Done when all three logs are shown.

**Phase 1, Windows vertical slice.** `new WebView(...)` opens `index.html`; a `data-call` button goes through the QuickJS router to PHP and shows the result. Closing exits cleanly with no hung threads.

**Phase 2, glue layer.** `bridge.js`, events, errors and timeouts. Done when 10,000 mixed calls finish with no deadlock or lost reply, and the window stays responsive while PHP sleeps for 5 seconds.

**Phase 3, plugins and content.** v1 plugins on Windows, in-app origin, `onRequest`, SQLite notes demo, error recovery.

**Phase 4, Android.** The same demo runs unchanged on an emulator and a physical device. Test back button, pause/resume, rotation and permissions.

**Phase 5, iOS.** The same demo passes on the simulator in CI, then on a device through TestFlight after I add signing secrets.

**Phase 6, public release.** `triad new | doctor | dev | build` (`build ios` generates a CI workflow), prebuilt runtimes, Windows zip and installer, Android APK/AAB, iOS IPA, docs, plugin guide, semantic versioning.
make it as composer project use github submodules for better mantain the project
