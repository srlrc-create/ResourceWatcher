# Contributing

1. Read the [PRD](docs/REQUIREMENTS.zh-CN.md), [architecture](docs/ARCHITECTURE.md) and [test plan](docs/TEST-PLAN.md). Prefer a small issue/PR with a specific measurable UX or safety improvement, not a broad feature expansion.
2. Test with synthetic/test-owned processes and providers. Use finite resource caps and isolated VM for pressure testing. Do not force-kill actual user processes or disable security controls.
3. No personal settings, paths, host identifiers, window titles, screen captures or process lists in commits or public reports. Use minimal synthetic data, explicit permissions, deterministic tests.
4. Preserve licensed code/headers; independent files use MPL-2.0, dependency source/version/hash/license must be documented. Do not copy proprietary competitors or redistribute unreviewed binaries.
5. Document build/test commands, actual results and skips. Performance targets are not claims. A PR must not regress main/rescue responsiveness, run silently at startup, add unbounded allocations or obscure errors.
6. Provide accessible, concise Chinese/English UI text, keyboard controls, and a no-clipping screenshot from a synthetic fixture when changing the UI.
