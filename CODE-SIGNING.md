# Code signing policy (pre-application)

ResourceWatcher is under active preview development. No public-trust project signing certificate or SignPath approval has been obtained. Unsigned portable builds are labeled as such. Do not treat a checksum, malware scan or source build as an Authenticode signature.

## Intended signing process
- Prefer SignPath Foundation's free OSS service, subject to its eligibility, source provenance and reputation review. See https://signpath.org/terms and https://signpath.org/apply. Do not claim an affiliation before approval.
- Each candidate binary must be reproducibly attributable to the exact public commit, a pinned GitHub Actions workflow, compiler/build metadata, explicit included files and SHA-256 manifest. The independent reviewable CI currently builds an unsigned preview only and uses no signing secrets. CI and release must be verified before reliance.
- The project's owner/maintainer will confirm committers, reviewers and release approvers, enforce MFA and separately approve signing requests. Never place signing keys or credentials in a repository. Final signing authority and roles are not set up yet.
- Sign our own executables only, not third-party vendor binaries or drivers. An optional privileged sensor host must have a trusted signature, protected installation and pinned vetted dependencies; launch only after explicit permission. No privilege expansion for the main program.
- On release, verify Authenticode chain, product name/version, exact artifact content and SHA-256. Maintain privacy and uninstall instructions, document security-sensitive changes and do not falsely claim support or malware-free guarantees.
- Once accepted, update the homepage/download pages with SignPath's mandated credit, named roles and actual signing status. No automatic public submission or acceptance of terms is implied by this document.

See PRIVACY.md, SECURITY.md, UNINSTALL.md, and docs/SENSORS-0.2.1.zh-CN.md for sensor/privilege boundaries.
