# Security policy

ResourceWatcher is a local Windows monitoring utility under development. Security is a release gate, not an optional setting.

- Default: no network, no telemetry, no administrator, no kernel driver, no automatic system changes outside user-approved actions.
- Never disable or bypass Microsoft Defender, HVCI, driver blocklists or application-control policies.
- No force-kill, arbitrary process suspension, undocumented system-cache purge, service/boot changes or unsolicited application installation.
- Safe actions require explicit user selection/profile and verified process identity, session, permissions, and safety exclusions. A corrupted or unsupported state fails closed.
- Optional hardware backends are separately reviewed for provenance, security, signature, exact version/sha and redistribution rights. Blocked/unsupported backend must not block core or rescue.

## Reporting vulnerabilities
Use GitHub's private vulnerability reporting / Security Advisories if offered for this repository; otherwise open a minimal issue requesting a private reporting channel without disclosing exploit steps or sensitive data. Never attach full logs, real process lists, machine identifiers, credentials or personal paths. Include version, affected component, minimal synthetic repro and impact. No unsupported promises of response times; advisories document affected and fixed versions when available.

0.1.0 is a preview; no stable release is claimed. Future release notes document supported versions and security fixes. The only force-termination calls in the source are limited to our own sandboxed GPU-query helper or test-owned child fixtures after timeout; they do not terminate user-approved applications.
