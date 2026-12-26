# Contributing to Triad

Thank you for your interest in contributing!

## Rules & Conventions
- Read [AGENTS.md](AGENTS.md) and [docs/SPEC.md](docs/SPEC.md) before opening a PR.
- Keep `deps.lock` and `THIRD_PARTY_NOTICES` updated whenever adding or bumping a dependency or submodule.
- Record significant architecture decisions in `docs/decisions/`.
- Never commit keys, certificates, or local build artifacts.
- Signing jobs never run on pull requests from forks.

## Running Checks
- Validate Composer metadata: `composer validate --strict`
- Windows build & tests: build with VS Build Tools + CMake + Ninja, then run `triad_phase2_stress.exe` and `triad_phase3_test.exe`.
- Android cross-compile: run `tools/php/android.sh [arm64-v8a|x86_64]` inside WSL2 (not `/mnt/c`) and verify 16 KB page alignment.
- iOS CI: automated via GitHub Actions (`macos-15`).
