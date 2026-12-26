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
