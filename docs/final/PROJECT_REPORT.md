# DataRecall final university project report

## Abstract

DataRecall examines whether specific file content remains visible within an authorized set of storage scopes. A reusable C++17 backend registers a reference fingerprint, locates matching files, tracks evidence in SQLite, and compares later scope observations with verified-absence baselines. A local dashboard and authenticated storage agents make results accessible on supported platforms. Release candidates provide an isolated synthetic demonstration for university assessment.

## Problem and proposed solution

Deleting a visible file can leave copies or derivatives in areas an operator is authorized to inspect. A deletion claim is especially weak when directories were unreadable, a storage agent was unavailable, or content changed while being observed. DataRecall records the search boundary and returns verified absent, remaining, or unknown. Exact SHA-256 checks establish evidence of matching observed bytes. Optional perceptual image fingerprints help surface derivatives for review. A confirmed reappearance requires comparable previous absence and later exact observation.

## Objectives and requirements

The application should capture a stable reference, check explicitly approved scopes, return exact and possible visual observations, retain local or authenticated remote evidence, show chronological events, and produce scoped reports. Nonfunctional requirements include bounded input and jobs, supported Windows and Linux builds, guarded filesystem traversal, explainable data structures, privacy-conscious defaults, and repeatable tests. Scope limitations and acceptance evidence are recorded in the [traceability matrix](REQUIREMENTS_TRACEABILITY.md).

## System architecture

CLI commands and a local REST dashboard invoke C++ file and verification services. The scanner opens guarded paths, traverses via DFS, and checks stability and identity as it fingerprints. Exact lookup uses SHA-256 and a custom HashTable with location lists. Optional perceptual lookup decodes bounded PNG/JPEG fixtures and searches a BK-tree by Hamming distance. Scope results carry coverage gaps into the history service. SQLite keeps references, local run observations, agent evidence and distributed run associations. A coordinator can add observations using explicit mutually authenticated loopback enrollment. A browser displays the result as text, state cards, evidence timelines and an SVG graph.

| Module | Responsibility |
| --- | --- |
| Core DSA | Queue, DoublyLinkedList, HashTable, Graph, GeneralTree, PriorityQueue and BKTree |
| Scanner and fingerprints | Authorized local paths, streaming SHA-256 and bounded perceptual inputs |
| Evidence and timeline | Ghost copies, verification coverage, reappearance intervals and offline agents |
| SQLite | Validated references, observations, associations and transactional backup |
| Networking | Fixed-scope agent requests, certificate pinning, replay ledger and reduced evidence |
| Dashboard | Local auth, approved IDs, status UI, lineage and printable scoped reports |

The [DSA explanation](DSA_EXPLANATION.md) documents all classes, actual production use and dry runs. The PriorityQueue is tested independently. The dashboard job scheduler is FIFO.

## Database and networking

Schema v1 records local references and runs. Schema v2 adds agent replay state and authenticated evidence. Schema v3 groups remote request IDs into dashboard reports. The verifier uses prepared parameters and validated observations, and writers are transactional. SQLite remains an operator-controlled plaintext store.

Agents expose only configured scope IDs over loopback TLS. Peers validate trust, identifiers and pins. The application stores peer-bound directory and time evidence. Cross-agent time uncertainty and unreachable scopes remain visible. Current event intervals give a range between observations. They do not identify when or why copying occurred.

## Design, security and evaluation

The browser UI is offline-capable once runtime dependencies are installed. It uses loopback checks, local sessions and same-origin protections. Path guards restrict filesystem operations. Fixed routes, rate limits and request bounds limit exposure. The [security notes](SECURITY_AND_LIMITATIONS.md) document remaining assumptions.

The test methodology uses deterministic synthetic files, real filesystem observations, subprocesses with temporary TLS certificates, transactional database tests, browser automation, sanitizers, and extracted release validation. Results and release provenance are recorded in the [testing report](TESTING_REPORT.md). The [BK-tree and SQLite measurements](DSA_EXPLANATION.md#dry-runs) retain their original datasets and interpretation.

## Limitations and future work

Live scans are not atomic snapshots. Scoped absence can become stale. Visual similarity is approximate. Windows alias and reparse handling depends on supported filesystem primitives. An unavailable agent produces unknown. Device-owner testing and authenticated Windows-to-Linux VM communication remain separate verification work. Future work could include tested snapshot integration, operator-controlled encrypted storage, signed distribution, stronger session isolation and broader device compatibility.

## Conclusion

DataRecall demonstrates practical data structure choices and explains the evidence supporting a scoped verification result. The portable demo walks from reference capture to reappearance and report recovery without relying on simulated backend responses.

## References

- [Architecture](../ARCHITECTURE.md)
- [SQLite foreign keys](https://www.sqlite.org/foreignkeys.html)
- [OpenSSL documentation](https://docs.openssl.org/3.5/)
- [Linux openat2](https://man7.org/linux/man-pages/man2/openat2.2.html)
- [Windows reparse points](https://learn.microsoft.com/en-us/windows/win32/fileio/reparse-points)
- [OWASP CSRF prevention guidance](https://cheatsheetseries.owasp.org/cheatsheets/Cross-Site_Request_Forgery_Prevention_Cheat_Sheet.html)
