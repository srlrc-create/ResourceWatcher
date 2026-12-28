# Verification plan · ResourceWatcher
No results are claimed until reproduced. All stress fixtures run in an isolated development/test VM with finite resource caps and automatic timeout; never deliberately exhaust the primary user's running laptop or touch real applications.

## Release gates (initial engineering budgets)
| Test | Target / pass criteria | Method |
|---|---|---|
| Clean idle, tray, 10 min | core-only native: P95 private <=15 MiB, working set <=25 MiB; CPU avg <=0.15% of ONE logical core; no continual timer busy-wait; no network or resident child process by default | Windows process counters, clock samples every 5 seconds; report avg/P95/max, CPU denominator and hardware. Optional provider measured separately. Managed prototype budget private <=30 MiB, WS <=45 MiB; benchmark and reconsider native if pressure gate fails. |
| Foreground idle, 10 min | P95 click-to-visible feedback <=100 ms; memory bounded, no lag during sensor query | instrument input→paint monotonic clock, repeated controlled synthetic clicks |
| Cold normal open | basic panel appears <=1 s P95, temperature can appear later | >=20 starts on target reference VM, no autolaunch on real PC |
| CPU stress 90–100% aggregate | P95 button→visible response <=500 ms, P99 <=1 s while OS scheduler responsive; Apply/Cancel remains functional, no high-priority escalation | controlled normal-priority VM workload; test a synthetic approved process and independent rescue; verify workload capped and automatically stops; report actual CPU occupancy |
| Memory pressure | P95 response <=1 s with sustained LowMemory signal / controlled VM available low but OS responsive; no unbounded allocation, UI drops detail safely | mock pressure + controlled VM test; cap stress at tested safe threshold; never intentionally trigger OS OOM. Measure self memory decrease vs normal. |
| Slow disk / hung sensor | main/rescue remains responsive, timeout state visible, no spawn storm | injected 30s delay, lost provider/IPC error, slow storage access; assert no waiting on UI thread; kill only test-owned provider helper if needed and verified |
| Rescue separate | independent rescue opens <=2 s P95 while main UI simulated blocked; same policy, no sensor/graph initialization; duplicate action serialized | force test-only fake UI delay, invoke rescue with test profiles; verify no main mutex dependency or unauthorized actions |
| Recovery | no process/handle growth, no unbounded queue, no alarm burst | pressure transitions, sleep/resume, GPU sleeping/hotplug, provider timeout/recovery; 8-hour soak, compare memory/handle snapshots |
| Metrics | correct units, timestamps, measured intervals and CPU normalization; available/commit distinct, absent != 0 | pure fixture vectors, compare with OS APIs/Task Manager documented differences. >64 CPUs group-correct or explicit unsupported. |
| Sensors | supported CPU/GPU/SSD temp confirmed per hardware, no false values or unsupported claim | controlled real hardware, independent trusted reference and same sensor semantics, not arbitrary avg; optional providers not included until license/signature checks. Test no wake on battery/idle separately. |
| Safety | 0 unauthorized targets, 0 forced kills, no action without explicit user selection/profile, no private logs | synthetic identity mismatch, changed/unsigned binaries, PID/HWND reuse simulation, missing window, blocked list, foreground, elevated/foreign/user mismatch, corrupted/replaced profile, concurrent action, cancellation. Test app simulates unsaved file and refusal. |
| Performance effects | honest post-action 5/30/60s trend, actual exit verification, no claim for no change | test-owned process with bounded allocations; can exit/refuse; compare baseline, report uncertainty and no benefit appropriately. |
| UX | first-use CPU/RAM immediately, no configuration needed; safe release first confirmation only once per exact profile; keyboard access; 100–200% DPI, zh/en readable, complete shortcut/title labels | UI screenshots synthetic; normal & pressure compact panels; verify no clipped controls, no focus stealing, no repeated warning popup, clear degraded/unknown state |
| Privacy/install | network-free core, no UAC, no unrelated file/system modifications, zero startup entry by default; exit stops every own worker | sandboxed VM diff and process lifecycle; allowlist artifact content, inspect release dependencies/license/sha; synthetic screenshots/logs only. |

## Definition of done
- Each feature PR has a failing-before/fixed-after test or justified measurable acceptance. Unit tests use deterministic clocks and fake providers; integration uses own fixture processes; do not claim real hardware verification with mocks.
- Build CI target supported architectures, warning-as-error for core, static analysis (C++ lifetime/RAII, integer overflow, handle leaks), error-path fault injection, no unbounded threading.
- Evidence per release: commit, toolchain, exact build commands, machine class & OS, unit/integration/skip count, cold/idle/pressure latency distribution, working/private/CPU and optional provider overhead, supported sensors/missing states, known limitations; file checksum and signature status. Avoid storing host usernames, paths, serials or real process lists in public logs.
- Stable release is blocked until independent rescue/safety/high-load gates and real hardware provider tests pass. “Works” must not mean reproduced only on developer's machine or asserted via source.

## Post-core optional AI guard gate
Add deterministic budget, UMA/non-double-counting, model already loaded, no available/unknown readings, engine timeout/offline, profile target-protection, pressure alert and disabled-zero-poll tests; real Strata 35B small-VRAM workload only with explicit test model, bounded isolated resources. Compare sustained decode speed, hard-page I/O and available RAM, not initial loading speed alone. No guarantees or HDD attribution from disk activity only. See [AI guard feasibility](AI-RESOURCE-GUARD.zh-CN.md).

## 0.2 dashboard / Resource Guard regression
- Default dashboard, model/game controls hidden until explicit Resource Guard entry.
- Daily and guard approvals are separate; generic target excluded even if accidentally approved. CPU release requires verified system pressure and a measured high contribution; candidate veto must not send a close.
- GPU parser preserves unknown and real zero, storage provider bounds descriptors and rejects missing sentinel. Real provider checks report aggregate availability only.
- Close-to-tray, minimize-to-tray, right-click Exit, Explorer re-registration, fresh tooltip; actual Windows Shell_NotifyIcon registration/modify test and synthetic off-screen hide/restore. Verify visible hover/overflow with user feedback.
- CPU package and unsupported disks/GPUs still require supported vetted providers; no security-policy changes. Full constrained-machine and long-soak gates remain.
## 0.2.1 native sensor regression
- Verify ACPI Kelvin and N/A conversion, distinguish zone vs CPU package in dashboard / tooltip; NVMe returned descriptor and offset bounds, valid composite temperature vs invalid zero; explicitly report partial disk capability. Only authorized aggregate hardware probes. Signing and privileged sensor host remain release gates.
## 0.3.0 external temperature source
- Verify exact CPU Package / AMD control and drive primary labels, valid Celsius or Fahrenheit values, duplicate disk groups, no inferred wrong units, stale/missing exports fail closed and synthetic input never implies authenticated provider. Verify actual selected sensor export and runtime resource cost with explicitly approved external package; no registry writes or driver start by ResourceWatcher.