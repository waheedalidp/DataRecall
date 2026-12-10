# Requirements traceability

| Requirement | Implementation | Verification |
| --- | --- | --- |
| Explicit authorized filesystem scope | FileScanner, LocalEntry and allowlist config | Scanner and dashboard API tests |
| Stable exact and optional visual fingerprints | Sha256, image decode and BKTree | Scanner, ghost copy and packaged fixture tests |
| Scoped deletion and reappearance | DeletionVerifier and observation history | Verification, history, SQLite, REST and browser suites |
| Persistent reports | Local observation/run IDs and v3 distributed report associations | DB rollback and backup contrived cases, API reload |
| Authenticated bounded agent | TLS enrollment, scope IDs and replay ledger | Real loopback processes and coordinator status tests |
| Safe local dashboard | Session and CSRF controls, config IDs and fixed loopback | REST negative cases and Playwright with real file evidence |
| Data lineage and printable reports | Evidence graph, scoped report and JSON export | REST graph assertion, browser node inspection and printable PDF |
| Desktop, tablet and mobile viewport | Responsive embedded CSS and accessible native controls | Playwright assertions and actual screenshots |
| Portable tested release artifacts | Release workflow, archive builder, platform launchers | Extraction, checksums, original-binary byte comparison, runtime and demo tests |
| University readiness | Final guides, viva, dry runs and team roles | Documentation review and synthetic presentation rehearsal supported |
| Physical laptop and VM | Owner-run procedure using authorized equipment | Pending separate validation |
| Signed distribution | Candidate metadata and checksum only | Pending any owner-approved official release |
