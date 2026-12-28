# ResourceWatcher · 资源哨兵

A lightweight, open-source Windows utility for hardware temperature monitoring, real-time resource tracking, and safe one-click resource optimization.

**0.1.0 preview: AI Resource Guard first.** Native Windows x64 C++17 application, no added driver or managed runtime dependency. Early test build, not a stable hardware-monitoring release.

## What works in this preview
- Manual per-model RAM/VRAM targets, operating-system/GPU margins, optional estimated resident-weight size.
- Distinguishes current contention, physically impossible plans, unknown readings, and current fit. Impossible plans do not close apps; offers quantified split/quantization/context/tiering suggestions without changing the engine.
- Native CPU, available physical RAM and commit; optional user-triggered NVIDIA GPU query via existing trusted System32 NVIDIA-SMI (no installed/bundled driver); unavailable is unknown. In manually selected running mode it observes system low-memory pressure and optionally reads system hard-page read counters; not a model-specific swap or token-rate diagnosis.
- User-approved exact executable allowlist (max 3), conservative protections, no force kill. Check is read-only; Reserve persists the explicit local profile and may request normal close only when budget is short and the target is verified. Rechecks and reports actual exit / pending / skipped, system-wide before/after RAM.
- Independent RAM-only rescue entry, no sensor or model invocation, guarded against stale profile revisions. No startup registration, network, telemetry, or model files.
- Chinese/English UI; local DPAPI-protected, versioned profile stored next to portable binary. No cloud or log upload.

**Limits:** Strata/Ollama/LM Studio/llama.cpp selectors are labels for manual budgets; no model discovery, automatic engine integration, token/s or physical residency guarantee yet. GPU query currently NVIDIA only; AMD/Intel/UMA and CPU/GPU temperature providers are planned. Profile mode does not prevent arbitrary other apps from allocating memory. Full pressure/VM and multi-device/DPI testing is required before stable release.

## Build and test
Windows 10/11 x64, Visual Studio 2022 with existing C++ x64 tools and Windows SDK. From the project folder:
```powershell
.\build.ps1
.\test.ps1
```
Run `bin\ResourceWatcher.exe` yourself. Portable release includes `ResourceWatcher-Rescue.cmd` or run `ResourceWatcher.exe --rescue` to open the separate RAM margin mode. `test.ps1 -ProbeGpu` is an explicit optional hardware read-only test; it may briefly wake a discrete GPU. The test-owned UI is off-screen, the close tests target synthetic project executables only.

## How to use
1. Choose a model/engine label and enter the **planned extra** RAM and VRAM when not loaded. Set the optional full-resident weights estimate if known. The user controls the OS/GPU safety margins.
2. Check first; no app is closed. For a known physical-capacity shortfall, use the recommendations to choose a different allocation/model/quantization, or supported intentional SSD tiering (slower). Nothing is downloaded or changed.
3. Explicitly approve an executable only if it is safe to close. Use Reserve to apply this list if actual capacity is short; if saves, permissions or identity validation fail, no apps are closed. No force termination. Saving prompts remain with the target app.
4. When the model is already loaded, switch to running mode; the budget checks only remaining margins. It does not infer hardware residency. Exit with the window close button or tray menu.

## Design / 设计文档
- [PRD (中文)](docs/REQUIREMENTS.zh-CN.md)
- [Architecture and safety](docs/ARCHITECTURE.md)
- [Verification and release gates](docs/TEST-PLAN.md)
- [AI Resource Guard feasibility (中文)](docs/AI-RESOURCE-GUARD.zh-CN.md)
- [0.1 implementation and evidence](docs/IMPLEMENTATION-0.1.md)

## License
MPL-2.0. See LICENSE and THIRD-PARTY-NOTICES.md.
