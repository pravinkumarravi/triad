# Security Policy

## Reporting a Vulnerability
Please **do not** open a public issue for security vulnerabilities. Report vulnerabilities privately via GitHub Security Advisories on `pravinkumarravi/triad`.

## Security Model
- Bridge messages are accepted **only** from the app's own origin (`https://app.example/` on Windows/Android, `app://local/` on iOS).
- External links open in the system browser.
- Default Content-Security-Policy ships with all served app assets; `data-into` writes strictly to `textContent` (never HTML).
- PHP disables `exec, shell_exec, system, passthru, proc_open, popen, dl` and restricts `open_basedir` to the app and per-user data directories.
- Plugins are compiled in at build time (no runtime dynamic loading, no FFI).
- Never commit keys, certificates, or tokens. Signing jobs never run on pull requests from forks.
