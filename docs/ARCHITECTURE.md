# Architecture

## Phase 1 runtime

CMake builds the C++17 terminal executable from `src/main.cpp`. The entry point writes the welcome screen to standard output and returns a failure status if the write fails. CTest launches the built executable and checks its exit status, standard error, and welcome text. The test resolves the executable through its CMake target so the same test can run with single- and multi-configuration generators.

## Phase 2 library

`datarecall_dsa` is a static CMake library in `src/core_dsa/`. Its classes live in the `datarecall::dsa` namespace and accept strings as reusable identifiers or payloads. Each class has a header and a source file. The six DSA test executables link to this library independently. The terminal executable displays the Phase 1 welcome screen when run without arguments.

The queue, list, adjacency lists, and collision chains own linked nodes with `std::unique_ptr`. Raw pointers track positions such as list tails, graph neighbors, and tree parents. The tree owns its nodes in a flat linked chain, independently of its parent and child links. Node cleanup is iterative. The hash table owns a bucket array, and the priority queue owns a growable array that it maintains as a binary max-heap. Traversal methods return snapshot vectors so callers own and can retain the results.

The graph is simple and undirected. It traverses only existing vertices and edges supplied by the caller and performs no network or filesystem I/O. The hash table indexes supplied fingerprint strings by bucket and associates each key with multiple distinct locations. It performs no content fingerprinting. The tree represents folder IDs and labels supplied by the caller. The library produces no storage verification results. See the [data structures guide](DSA_GUIDE.md) for operation contracts and complexity.

## Phase 3 scanner

The optional `datarecall_scanner` target links the DSA library and OpenSSL Crypto. `FileScanner` observes caller-authorized local files, the platform guard owns read-only handles and rejects unsafe paths, and `Sha256` streams bytes through EVP. The CLI presents coverage, elapsed time, and fingerprint groups, while the reusable result exposes file metadata, issues, the directory tree, and the fingerprint index. The queue adapter consumes one preauthorized path at a time. Phase 3 does not produce deletion or resurrection results.

See the [file scanner guide](FILE_SCANNER.md) for path boundaries, operation details, and complexity.

## Phase 4 ghost copy detection

The optional scanner build includes `datarecall_ghost`. A search uses the Phase 3 read-only guards for the reference and each authorized root. The SHA-256 chunk visitor can capture selected, bounded bytes from the same observation, releasing them to the image decoder only after the stability checks. The custom HashTable supplies exact locations. The BK-tree indexes supported non-exact image candidates by 64-bit Hamming distance. The result keeps matches independent of scope issues and consults a caller-supplied inventory to mark exact matches as known or newly discovered. See the [ghost copy guide](GHOST_COPY_DETECTION.md).

## Phase 5 saved fingerprints and verification

Guarded file registration captures a bounded, versioned reference record and creates its output exclusively. The copy engine accepts either a live file or a saved record. Saved mode compares fingerprints without requiring the original path. The verification module registers distinct scopes and applies state precedence separately to each scope and to the overall findings. Its percentage measures the share of registered scopes verified absent under the requested policy. See the [deletion verification guide](DELETION_VERIFICATION.md).

## Phase 6 observation history

The scanner passes guarded directory identity through copy and verification evidence. The history engine derives stable configuration keys and assesses earlier comparable observations. `ObservationStore` separates the timeline from local storage. The file implementation validates bounded snapshots and publishes append transactions under a sibling lock. See the [resurrection guide](RESURRECTION_DETECTION.md).

## Phase 7 SQLite evidence storage

The optional database module implements the Phase 6 ObservationStore contract with SQLite. A transaction records a run and its scoped evidence and assessments together. The shared classifier reads earlier observations through a reference and scope index. Legacy file formats remain available. See the [database guide](DATABASE.md) for the relational model and backup workflow.

## Module boundaries

| Directory | Responsibility |
| --- | --- |
| `src/core_dsa/` | Handwritten queue, list, hash table, graph, general tree, and priority queue. |
| `src/file_scanning/` | Read-only file observations within approved local roots, with explicit coverage and failure reporting. |
| `src/cryptography/` | Content fingerprints from a reviewed cryptographic implementation. |
| `src/ghost_copy_detection/` | Report exact copies, known locations, and possible visual matches within caller-authorized scopes. |
| `src/deletion_verification/` | Evaluate evidence against the requested deletion scope and assign a storage state. |
| `src/resurrection_detection/` | Persist authorized observations and classify comparable exact or visual reappearances. |
| `src/networking/` | Communicate with explicitly authorized, authenticated storage servers. |
| `src/database/` | Persist references, runs, scoped observations, evidence, and assessments in SQLite. |
| `src/frontend/` | Present evidence, storage states, and coverage gaps to the user. |

The terminal CLI presents evidence supplied by verification and networking modules. Tests can exercise evidence handling independently of terminal formatting. The frontend directory is reserved for the Phase 9 dashboard.

## Storage states

Every result applies to a file identity, a defined storage scope, and an observation time.

| State | Required evidence |
| --- | --- |
| **Verified** | A completed check establishes that no matching copy was observed across the defined authorized scope. The result applies to that scope and observation time. |
| **Remaining** | A matching copy was observed within the defined scope. Other locations can still have coverage gaps. |
| **Unknown** | Evidence is insufficient to establish absence or confirm a remaining copy. Examples include an unreachable server, a permission error, or incomplete coverage. |

Record coverage gaps alongside the result. A resurrection finding requires a prior **Verified** observation followed by a comparable **Remaining** observation. A first successful observation after an **Unknown** result can establish a remaining copy, with its earlier history still unknown.

## Phase 8 distributed networking

`src/networking/` contains the TLS transport, bounded JSON protocol, configuration parser, coordinator, storage agent, and remote SQLite store. The agent feeds an explicitly configured directory and minimized saved fingerprint into the existing verifier. The coordinator authenticates and correlates each returned observation, commits a remote batch, and applies Phase 6 comparison independently per agent and scope. See [Distributed Networking](DISTRIBUTED_NETWORKING.md).

## Phase 9 local dashboard

The frontend embeds a responsive HTML/CSS/JavaScript UI and serves it from a loopback C++ REST service. The service checks operator-configured IDs before calling the shared registration, verification, SQLite and authenticated coordinator modules. A bounded FIFO worker runs scans away from HTTP handlers. See the [dashboard guide](DASHBOARD.md).
