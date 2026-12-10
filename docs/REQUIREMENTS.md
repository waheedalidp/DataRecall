# Requirements

## Phase 1 acceptance

- Build a terminal executable with CMake in standard C++17 mode.
- Display the DataRecall name, tagline, and welcome message on startup.
- Register an automated CTest smoke test that checks the process exit status and terminal output.
- Reserve directories for all planned modules and explain their responsibilities.
- Provide build and run instructions for Linux and Windows.

## Phase 2 acceptance

- Manually implement a queue, doubly linked list, separately chained hash table, adjacency-list graph, general tree, and binary heap priority queue.
- Register an independent automated test suite per structure and retain the terminal smoke test.
- Use synthetic data to test data structure behavior and document operation semantics and complexity.

## Phase 3 acceptance

- Scan only the caller-authorized directory with read-only depth-first traversal. Reject links and junctions and report coverage gaps.
- Record regular file metadata and fingerprint stable reads using OpenSSL EVP SHA-256. Group equal fingerprints by relative location.
- Preserve the no-argument welcome screen and register automated synthetic scanner and hashing tests.
- Handle unreadable entries, filesystem changes and cancellation without reporting them as complete scans.

## Phase 4 acceptance

- Compare an explicitly authorized reference with one or more authorized roots using SHA-256.
- Classify an exact match as newly discovered only when its location is absent from the known-location inventory.
- Use local bounded PNG and JPEG decoding, a 64-bit DCT fingerprint, and a custom BK-tree for possible visual matches.
- Report evidence gaps independently of positive matches. Keep the Phase 3 read-only boundaries and use synthetic fixtures for development and tests.

## Phase 5 acceptance

- Register guarded SHA-256 and optional versioned perceptual fingerprints in a validated local record.
- Use saved fingerprints without requiring or excluding the original path. Preserve exact and visual evidence and coverage independently.
- Report remaining, unknown or verified-absent states and a percentage scoped to distinct registered directories.
- Create records exclusively and keep scanning read-only.

## Phase 6 acceptance

- Record manually initiated scoped verification with stable scope configuration, guarded identity, policy, time window, and matching evidence.
- Compare chronological compatible observations, retain gaps, and report reappearance episodes without duplicate alerts for an existing copy.
- Persist bounded local history with validation, locking and atomic protection against interrupted writes.

## Phase 7 acceptance

- Persist references, verification runs, scoped evidence, and event assessments in versioned SQLite tables.
- Use bound statements, enforce relational constraints, and provide transactional imports and backup.
- Preserve Phase 6 assessment semantics for identical timelines and provide bounded indexed history queries.

## Requirements for later phases
- Communicate with multiple explicitly authorized storage servers and authenticate responses before using them as evidence.
- Report ghost copies, deletion verification, and resurrection only when backed by observations. Never generate fake verification results.
- Distinguish **Verified**, **Remaining**, and **Unknown**. Report authorization failures, read errors, unreachable hosts, and other coverage gaps.
- Never automatically delete personal files.
- Reuse the handwritten DSA classes and test how callers use them. Keep header declarations separate from source implementations and document complexity for new operations.
- Keep Windows and Linux support practical. Document platform differences and use portable code where possible.

## Phase 8 requirements

Require explicitly enrolled agent and coordinator TLS certificates, an operator-selected allowlist, bounded protocol parsing, durable replay protection, and correlated remote evidence. A transport or authentication failure produces unknown. Use per-agent timelines with conservative clock checks. Retain separate local and remote evidence and keep the executable's local commands available when networking dependencies are unavailable.

## Phase 9 requirements

Require a local authenticated session, strict Host and Origin checks, CSRF protection, a restricted offline asset bundle, and operator-approved input and scope IDs. Render untrusted evidence as text. Keep scan and event logic in C++. Require an overall HTTPS timeout for dashboard-triggered remote verification. Scope percentages and reports to a selected run and policy.
