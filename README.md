# ResourceWatcher · 资源哨兵

A lightweight, open-source Windows utility for hardware temperature monitoring, real-time resource tracking, and safe one-click resource optimization.

**0.3.2 preview: optional HWiNFO CPU and disk temperatures, including Simplified Chinese labels and Unicode Celsius/Fahrenheit units.** Native Windows x64 C++17; the default build adds no driver or managed runtime dependency. Still a preview, not a stable hardware-monitoring release.

## Everyday use
- The default homepage reports live CPU, physical RAM, NVIDIA GPU and VRAM usage. Where the device supports the built-in Windows storage query, it reports the highest valid disk sensor temperature and the count of readable disks. Unknown readings are explicitly unavailable, not zero. ACPI platform thermal zones are shown separately (not CPU package). NVMe health metadata is a read-only storage-temperature fallback. Exact CPU package / AMD control temperature and additional disk primary temperature can be displayed through the optional HWiNFO Gadget export, when a separately running signed provider has been selected by the user. The default remains native and driver-free. No third-party binary is bundled. Independent signed sensor host and broad GPU coverage remain future work.
- The notification-area icon shows compact CPU/RAM/GPU/VRAM and available sensor temperatures on hover. Close or minimize the window to remain in the tray; right-click Exit actually quits. The icon may be in Windows' overflow area. The application does not change that system preference.
- Optimize checks current pressure, only requests normal closure of explicitly approved applications, and reports actual exits/pending/skips. If RAM headroom is sufficient, high CPU is considered only after fresh high-load samples and a measured approved process contribution; no pressure means no closure. There is no clearing of standby RAM or forced termination. Resource details opens Windows Task Manager only on demand.
- Daily approvals and Resource Guard approvals are separate local encrypted presets. The independent RAM-only Rescue entry uses the daily preset. No auto-start, service, network, telemetry or automatic update.

## Advanced Resource Guard
Open from the homepage or tray menu. Choose an AI engine/manual model, or a general Game/App target executable. Enter planned extra RAM/VRAM, safe system margins, and optional resident weights for AI. Running mode checks remaining margins. Distinguishes actual contention from physical impossibility or unknown data. Recommendations differ for models and other applications; no automatic engine, quality, download or model changes. For Game/App, the selected executable name is protected even if it appears in the approval list. Extension processes must not be independently approved; multiple distinct process groups and automated engine telemetry are future work.

No Windows API provides arbitrary exclusive RAM/VRAM reservation. The feature offers capacity checks and safe, user-approved release, not hard isolation or guaranteed performance.

## Build and test
Windows 10/11 x64, Visual Studio 2022 native x64 tools and Windows SDK.

```powershell
.\build.ps1
.\test.ps1
```

Launch `bin\ResourceWatcher.exe` yourself. Portable release includes `ResourceWatcher-Rescue.cmd`. Optional `test.ps1 -ProbeGpu` checks aggregate GPU readings; `bin\RWCoreTests.exe --disk-test` checks only the count of readable disk temperatures (no names, paths, files or sectors). Opening the dashboard or hovering when readings expire may briefly wake a GPU or storage device. No periodic GPU/storage queries are initiated when hidden unless you hover. Only synthetic project GUI fixtures are used for action tests.

## Design
- [Product requirements (中文)](docs/REQUIREMENTS.zh-CN.md)
- [Optional HWiNFO Gadget source (中文)](docs/HWiNFO-OPTIONAL.zh-CN.md)
- [0.2.1 native sensor and signing plan (中文)](docs/SENSORS-0.2.1.zh-CN.md)
- [0.2 dashboard and sensor design (中文)](docs/DASHBOARD-0.2.zh-CN.md)
- [Architecture and safety](docs/ARCHITECTURE.md)
- [Verification and release gates](docs/TEST-PLAN.md)
- [AI Resource Guard feasibility (中文)](docs/AI-RESOURCE-GUARD.zh-CN.md)
- [Historical 0.1 evidence](docs/IMPLEMENTATION-0.1.md)

MPL-2.0. See LICENSE and THIRD-PARTY-NOTICES.md.

## Release and privacy policy
[Code signing policy (pre-application)](CODE-SIGNING.md) · [Privacy](PRIVACY.md) · [Uninstall](UNINSTALL.md). Current release candidates are unsigned; the public CI is intended for verifiable preview builds, not a claim of signed release.
0.3.2 preview adds cached per-device temperature details and explicit HWiNFO connection status. Users may select and explicitly start an independently obtained, valid REALiX-signed HWiNFO64.exe; it is never downloaded or started automatically and its path is retained only for the current session. No device serial numbers or data are logged.
