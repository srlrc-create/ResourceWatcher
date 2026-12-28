# Architecture · ResourceWatcher
Design baseline; no implemented capability is implied. Native, read-only-first and failure-isolated.

## 1. Architecture decision
Prefer a small native Win32/C++17 or C++20 core for the long-term product, because responsiveness under severe resource pressure is a primary requirement. Native common controls/GDI, Unicode, no Electron/browser runtime/heavy UI framework. Confirm existing compiler availability and benchmark the first prototype; if tooling is absent, use existing C# WinForms/.NET Framework 4.8 only as an explicitly measured transitional prototype, not a reason to auto-install a toolchain. Do not introduce two independent implementations of the safety rules. Hardware providers may be separate managed helpers if needed; the monitor and emergency path must not load them in-process. Never add resident complexity merely to hit a synthetic benchmark.
 
```text
                 Main panel / tray / hotkey (normal UI)
                             | atomic immutable snapshot
    Fast Win32 CPU/RAM sampler -----> latest-only snapshot + fixed history
        low-priority optional work         |   (no async backlog)
    on-demand process metrics ------------+
    optional isolated sensors -> timeout/IPC -> value+status
                             |
                   Safe action controller (single action mutex)
                             |
           Explicit approved profile -> identity/safety recheck
                      -> graceful close request -> observed result
                             |
        Independent minimal native rescue entry -> same action core
          (fails closed, cannot bypass rules; no sensor dependencies)
```

## 2. Module boundaries
| Module | Responsibility | Restrictions |
|---|---|---|
| CoreMetrics | CPU busy-time delta, memory Available/Commit and basic device state | Pure documented Win32 API; no WMI/PowerShell in fast path, no network or driver installation. CPU groups >64 explicitly validated. |
| Scheduler | One bounded sample per provider; monotonic timestamps; foreground/background/pressure modes | At most one later request per cadence; missed ticks collapse, older results discarded; normal shutdown cancels; no nested UI waits or unbounded tasks. |
| Sensors | Optional per-device provider process, capability discovery + version, status | Read-only. Driver/SMBus/EC interactions beyond MVP separately audited; respect protected/sleeping devices. Slow query isolated, disconnect/retry bounded, backoff; no global lock across providers. |
| ProcessMetrics | On demand enumerate current-user process identity & CPU/memory statistics only | Process grouping based on verified identity, not arbitrary name; no titles/command lines/file reads. Time budgets, partial results labeled. Cache identity not action authority. |
| Policy/Profiles | Versioned local configuration and explicit user-selected allowlist | Monotonic consent/version; unknown/tampered/corrupt profile = empty, no action. Only explicit actions allowed. Never approve by executable name alone or broad parent ancestry. |
| ActionCore | Apply approved actions to verified current targets, asynchronously | Refuse system/security/critical/driver/foreign-session/elevated/foreground/active-sensitive apps; no kill, no process tree termination, no service/registry changes, no undocumented memory purge. Verify exact process handle, owner/session, PID/start time, path/file identity and signature/hash, unique action ID, HWND/PID before normal close. |
| Recovery / Rescue | Minimal UI on demand; independent entry/mutex from monitor but serialized actions | Uses same compiled safety policy. No requirement main UI, sensor helper, telemetry or graphs is responsive. Never force-close; no privilege escalation. |
| UI + presentation | Accessible native controls; format only cached immutable snapshot; appear immediately | Window/message handlers only enqueue lightweight requests & paint snapshot, no synchronous query, process wait, signature/hash, disk/network/IPC or driver call. Never block on worker. |
| Storage | Local-config atomic version + backup, bounded history in memory; explicit exports | No personal data committed. Config store separate from source, no default persistent process history. Worker write/flush allowed only after user action; no hot-path writes. |

### Process identity model
Identity is not a display label: `{pid,startTime,session,owner,canonicalExecutableIdentity}`. A saved profile references an exact user-verified executable location/identity and allowed action. On apply reacquire with least query rights, verify handle and creation time; confirm correct executable identity and same user's interactive session. Revalidate candidate window ownership before asynchronous close request. Any changed path, binary/update or signer mismatch requires fresh explicit approval; unsigned software can be explicitly selected with exact hash but must match. App groups are display-only, not authorization to terminate every process with same name. No window titles, command lines, document content, keystrokes, browser history or clipboard. Dismissed/saved profile never silently adds new binaries. Denied or no main window: skipped. No action if identity cannot be established before deadline.

## 3. Lock-free/bounded hot path
- UI reads latest immutable snapshot via atomic pointer/ref; sampler updates latest snapshot, not a growing event queue. Keep history e.g. fixed 720 slots * per-metric bounded data; aggregate older samples. No heap allocations or heavy graph redraws in each low-memory UI tick when possible. Limit visible rows (top 5, virtualized detailed view).
- Timer uses measured elapsed monotonic time; UI redraw at sample change/visibility, no busy loops or high precision timers. Async provider requests have cancellation generation IDs and deadline. When no provider is active or minimized, pause graphs and unnecessary process stats.
- Cold start renders basic controls first, starts core sampling second, opens any optional helper only after explicit enable. Sensor backend discovery can't delay the first screen; lost/blocked provider yields capability state, close stale state and backoff e.g. 10, 30, 60, max 300s, with manual retry. Worker-level deadline 1–3s; storage/slow vendor call separate budgets, no repeated spawn storm. On sleep/resume invalidate timestamps and reseed deltas, no stale alarming.
- Main process Normal priority so interaction can respond under ordinary scheduler load; lower priority/background QoS optional collection threads only. Never mark whole process High/Realtime or prioritize sustained work above system. Rescue action bounded and normal priority; still impossible to guarantee response when OS/driver/disk entirely stalled.

## 4. Pressure state machine
| State | Entry (initial heuristics; calibrated by tests) | Work allowed |
|---|---|---|
| Normal foreground | Window visible | core sample 1–2s; optional sensors 5–10s or supported rate; process list only visible; lightweight history |
| Background | Tray only | core 5s; optional temp 10–30s, storage 30–60s if awake; stop graph and detailed scan |
| Pressure | OS low-memory notification OR sustained high CPU/commit/low available over multiple samples | retain CPU/RAM, input and bounded action core; 2–5 s, no heavy refresh/graph/disk history. Drop detail caches, stop optional providers safely, show “精简监控” |
| Emergency | Explicit action / unavailable UI / sustained pressure | render minimal UI from latest snapshot, fast identity-only scan of approved list; independent native command process if needed; no sensor queries or full process ranking |
| Recovering | Pressure clears for >=30s and stable samples | restore optional jobs slowly, no sudden burst; never automatically take system actions |

Use `CreateMemoryResourceNotification/QueryMemoryResourceNotification` for OS pressure signal. CPU/RAM are independent inputs; thresholds are not universal hardware diagnoses. Hysteresis avoids flapping; user may view reason and actual time. High load cannot trigger application closing by itself.

## 5. One action transaction
1. Create plan from user-approved profile/explicit selected target; freeze explicit names, action ID, time. Default plan empty. Preview for new target; repeat approved plan only on button/hotkey invocation.
2. Acquire per-user action mutex non-blocking with timeout. Return “操作已在进行” instead of queueing. Independent rescue uses same mutex and rules.
3. Reacquire process handle / identity for each target; deny foreground/blocked identity, report skipped, no auto escalation or fuzzy name matching. Send ordinary window close to verified HWND; asynchronous; never Kill, SuspendThread, WMI terminate or close job handle for user apps.
4. Observe exit within finite deadline (e.g. 8s initial); user may be saving. Leave untouched and report pending/timeout, no forced kill. Cancel prevents further actions, cannot rewind already sent request.
5. Sample pre/post available RAM + commit + CPU 5/30/60s (aggregate only). Mark results with actual exit evidence and time; changes may reflect other workloads. No falsely claimed freed bytes or “score”.
6. Release mutex, show compact results; actions local and ephemeral. Optional export user initiated and redacted, no window title, path, username, machine fingerprint.
 
## 6. Sensor model
`Metric {deviceId,semanticKind,providerId,unit,value?,sampledAt,status}`. Status = OK / Unavailable / Unsupported / PermissionDenied / Sleeping / Stale / Timeout / BlockedByPolicy. Missing value is null—not 0. Distinguish CPU package, core max, GPU edge, hotspot, VRAM, motherboard and SSD. Source-specific threshold only when verified, otherwise user-set advisory threshold; sustained warning and hysteresis. Do not pretend generic ACPI thermal zone equals CPU package.
- Basic metrics and supported temperature data through OS/vendor public read-only APIs; storage reliability temp optional, vendor GPU APIs require existing compatible driver, do not wake sleeping discrete GPU by default; real devices compatibility tested.
- Later LHM provider: pinned exact release, verify signed driver/package provenance, Defender, licensing and per-device matrix; no vulnerable WinRing0, no security bypass, no install without explicit user action. Decline or block → base app still works. Keep provider out of main/rescue process.

## 7. Packaging & build
Windows 10/11 x64 initially; ARM64/older releases explicit later compatibility test, not claimed. Native signed release goal; unsigned preview clearly labeled with SHA-256 + source reproducible build; no bundled kernel drivers until review, no background updater, auto-start opt-in only. Core and rescue shared static library/build, provider protocol schema versioned, no arbitrary dynamically loaded user code. Same-user pipe ACL, bounded message size & fields, explicit request ID, no remote connections, no commands in sensor IPC. Toolchain version pinned, tests use fake sensor/metrics and test-owned fixtures. Public source includes license headers, third-party notices, tests; build outputs/settings/logs excluded.

## 8. Authoritative references
- [Microsoft memory pressure notifications](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-creatememoryresourcenotification)
- [Windows UI messages must not block](https://learn.microsoft.com/en-us/windows/win32/learnwin32/writing-the-window-procedure)
- [Windows scheduling priorities](https://learn.microsoft.com/en-us/windows/win32/procthread/scheduling-priorities)
- [Orderly close behavior](https://learn.microsoft.com/en-us/dotnet/api/system.diagnostics.process.closemainwindow)
- [Memory footprint and available cache](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/memory-footprint-optimization)
- [Microsoft vulnerable WinRing0 driver alert](https://support.microsoft.com/zh-cn/windows/security/threat-malware-protection/microsoft-defender-antivirus-alert-vulnerabledriver-winnt-winring0)

## 9. Optional AI guard boundary
A user-enabled advisor derives independent per-device and host-memory budgets from current core metrics, manually supplied or approved engine estimates, and verified runtime status. No dummy reservations, process injection, memory locking or global limits. Adapter I/O is bounded and isolated from the UI, rescue and core; disabled means no polling or child process. Protect selected engines from the action core, reuse user-approved release profiles; no automatic model launch or unload. See [feasibility](AI-RESOURCE-GUARD.zh-CN.md).
