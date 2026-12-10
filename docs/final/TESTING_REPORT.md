# Testing report

Phase 10 local Linux strict GCC Debug and Release builds each passed 27 CTest suites with required PNG/JPEG, SQLite, networking, dashboard and Playwright enabled. The count includes all 26 Phase 9 suites and one new demo workspace suite. Debug and Release cover the same expected behaviors. Both include actual TLS agents and a real REST and Chromium integration.

| Layer | Evidence checked |
| --- | --- |
| DSA | Independent operations and ordering, traversal and collision behavior |
| Filesystem and crypto | Stable SHA-256 reads, symbolic link or junction boundaries, permission denial as an unprivileged user, bounded decoder behavior |
| Verification | Exact and visual evidence, scope states, unknown/error propagation |
| History and SQLite | Event precedence, rollback, duplicate handling, v1/v2/v3 migration, persistent grouping, backup and recovery |
| Networking | Accepted and rejected enrollments, nonce replay, availability, authenticated verification |
| REST and dashboard | Session, CSRF, origin and host checks, bounded payloads, XSS safety, startup and restart, cancellation, printable PDF and report exports |
| Release demo | Fresh isolated workspace, invalid configuration, immutable pre-existing workspace and guarded paths |
| Extracted archive | Runtime check, checksum, complete allowlist, tested binary byte identity, real Launcher and REST run, three states, reappearance and persistence |

The suite distinguishes platform-dependent scanner paths. Linux CI runs CTest under a dedicated unprivileged account. Windows exercises WIC and junction behavior and may skip Linux-specific filesystem cases or unsupported Windows ACL fixtures. See the final run logs for the exact platform skips. Linux ASan, leak detection and UBSan run on the same test sources with a separate build.

The final PR workflow verifies its exact head commit. Successful candidate uploads follow Release CTest and the extracted archive check. Download candidate checksums, sizes, metadata and screenshots from that run. Test evidence is kept in CI rather than embedded output values that would change on every commit. [Actions workflow history](https://github.com/waheedalidp/DataRecall/actions/workflows/phase-3.yml)

Hosted Windows CI and hosted Debian Linux CI are evidence for their runner configurations. Real authenticated networking used separate loopback processes. The owner's Windows 10 laptop and cross-device VM pairing are pending owner-performed checks. [Device test instructions](DEMONSTRATION_GUIDE.md#owners-windows-laptop-and-authorized-linux-vm)
