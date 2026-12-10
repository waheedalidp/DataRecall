# Targeted defensive review

| Boundary | Controls and residual limits |
| --- | --- |
| Local filesystem | Approved root or file inputs. Linux guarded handles/openat2 block symbolic links and descendant mount crossings. Windows checks reparse points including junctions. Identity and before/after stability checks reduce substitution risk. Live filesystem changes can still leave incomplete coverage. Windows aliases and case-sensitive paths merit conservative interpretation. |
| Image and reference parsing | Bounded PNG/JPEG input, dimensions and pixels. Controlled decoding and bounded versioned saved-reference records. A perceptual match can be a false positive and visual transforms can be missed. Exact SHA-256 evaluates observed bytes. |
| History and database | Prepared statements, strict expected schema, foreign keys, transaction rollback, bounded pages, and single-transaction report grouping. SQLite and saved references are plaintext and remain sensitive. OS permissions and private backups control access. |
| TLS and replay | Explicit enrollment, expected cert identity and trust, scoped identifiers, and durable replay admission. Fixed loopback runtime. An authenticated peer can still supply bad evidence if its host is compromised. |
| Deadlines and jobs | Fixed-size requests, bounded responses and queues. Supported streaming HTTP deadline required for dashboard-triggered remote verification. Older deployments still have explicit health checks using I/O timeouts. Slow filesystem calls can delay cooperative cancellation. |
| Browser | Exact Host, Origin checks, independent tokens, HttpOnly cookie, CSP, no-store and text-only rendering of evidence. Host and browser profile integrity matter. Loopback HTTP relies on the local OS. Local processes or extensions with sufficient access can read or manipulate the session. |
| Reports and lineage | Reports describe a scoped observation and policy. The graph documents observations and matches. An unavailable scope or unresolved visual candidate can yield unknown. Paths, fingerprints, PDF, JSON and logs should stay private. |
| Release | Candidate binaries are unsigned. Artifacts use private repository access and SHA-256 checksums. The operator's Windows security policy remains in force. The workflow keeps downloaded/private material and generated evidence databases outside Git. |

Phase 10 rejects dashboard database paths inside a local scan root, and rejects directly selecting the database as an approved registration input. Scope comparison uses normalized path components and Windows case rules. OS alias behavior remains a limitation. Demo preparation requires an empty guarded workspace. Windows generates a private ACL and Linux uses an owner-only directory and umask. The demo never writes into the configured real evidence workspace.

New distributed report ID mappings are persisted and validated against associated remote observations during retrieval. A report may remain unknown even though communication succeeded. Ghost search and in-flight job views remain process-local. Saved verifications survive restarts. Perceptual evidence and live snapshots cannot establish permanent, worldwide or forensic erasure.

## Dependency review

Review date 2026-12-10. The CI header is pinned to cpp-httplib 0.70.0. The reviewed upstream advisories included input-handling issues affecting older release ranges and a TLS verification issue specific to older non-OpenSSL backends. The pinned release uses OpenSSL. The dashboard's version-sensitive timeout gate keeps the supported streaming path separate from the legacy path. SQLite correctness and security fixes are tracked in its release notes. Use maintained distribution runtime builds, its advisory feeds, and the actual package versions in BUILD-INFO.json. Review results describe this source review and the exercised fixtures.

- [cpp-httplib security advisories](https://github.com/yhirose/cpp-httplib/security/advisories)
- [OpenSSL published vulnerabilities](https://openssl-library.org/news/vulnerabilities/)
- [SQLite release and security fixes](https://www.sqlite.org/changes.html)
- [nlohmann-json security page](https://github.com/nlohmann/json/security/advisories)
- [Debian libpng tracker](https://security-tracker.debian.org/tracker/source-package/libpng1.6)
- [Debian libjpeg-turbo tracker](https://security-tracker.debian.org/tracker/source-package/libjpeg-turbo)
- [Bundled notices and license references](../../THIRD_PARTY_NOTICES.md)
