# Contributing to Neon Drift

Thank you for contributing!

## Code Style

- **C++20** standard (`/std:c++20`, `/W4`, `/utf-8` on MSVC).
- Keep headers self-contained and use `#pragma once`.
- Use `snake_case` for filenames, functions, and variables; `PascalCase` for types.
- Add Catch2 tests in `tests/` for new core, physics, or networking logic.

## Commit Convention

Use Conventional Commits:
- `feat:` new feature
- `fix:` bug fix
- `chore:` build, tooling, or maintenance
- `refactor:` code restructuring without behavior change
- `test:` adding or updating tests

## Pull Requests

1. Ensure `cmake --build build --config Release --parallel` succeeds with zero warnings.
2. Ensure `ctest --test-dir build -C Release --output-on-failure` passes.
