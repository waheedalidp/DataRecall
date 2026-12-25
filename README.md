# DataRecall

**DSA-driven data deletion verification and ghost copy detection**

DataRecall is a C++17 university project that applies custom data structures and algorithms to a practical digital privacy problem: determining whether a registered file still exists within authorized storage, even if it has been renamed or visually modified.

The system performs read-only checks, records evidence, and presents results in a local web dashboard.

## Core features

- **Exact copy detection:** SHA-256 fingerprints identify files with matching bytes.
- **Visual similarity search:** perceptual image hashes and a BK-tree find possible resized or recompressed PNG/JPEG copies.
- **Deletion verification:** checks registered files against authorized storage scopes.
- **Reappearance detection:** compares historical observations to identify a confirmed return after verified absence.
- **Persistent evidence:** SQLite stores observations, results, and verification history.
- **Dashboard and optional distributed verification:** the local browser interface displays evidence, reports, and lineage; enrolled storage agents communicate using mutual TLS.

## Data structures and algorithms

The core data structures are implemented as C++ classes in [`src/core_dsa/`](src/core_dsa/), with headers, source files, and independent tests.

| Structure | Application in DataRecall | Key complexity |
| --- | --- | --- |
| [Queue](src/core_dsa/queue.cpp) | FIFO scheduling for authorized scan and verification jobs | Enqueue/dequeue: O(1) |
| [Doubly linked list](src/core_dsa/doubly_linked_list.cpp) | Matching file locations and snapshot timeline positions | End insertion: O(1); search: O(n) |
| [Hash table](src/core_dsa/hash_table.cpp) | Exact fingerprint indexing and agent lookup | Expected key lookup: O(1); worst case: O(n) |
| [General tree](src/core_dsa/general_tree.cpp) | Observed directory hierarchy | Lookup/traversal: O(n) |
| [Graph](src/core_dsa/graph.cpp) | Evidence lineage and recorded relationships | BFS/DFS: O(V + E) |
| [BK-tree](src/core_dsa/bk_tree.cpp) | Perceptual similarity search using Hamming distance | Worst-case node visits: O(n), plus result sorting |
| [Binary heap priority queue](src/core_dsa/priority_queue.cpp) | Implemented and independently tested priority selection; not used by live FIFO scheduling | Peek: O(1); insertion amortized O(log n); removal O(log n) |

The scanner uses iterative depth-first search; the graph and general tree also support traversal operations. See the [DSA explanation](docs/final/DSA_EXPLANATION.md) for dry runs, complexity qualifications, use cases, and measured benchmarks.

## How it works

1. Register a reference file and save its fingerprints.
2. Select an explicitly authorized storage scope.
3. Traverse files and compare exact fingerprints or supported visual fingerprints.
4. Record the result as **REMAINING**, **VERIFIED_ABSENT**, or **UNKNOWN**.
5. Store observations and compare compatible checks to identify reappearances.
6. Review evidence, lineage, and reports in the dashboard.

Verification is scoped to the directories, policy, and time observed. It does not prove permanent deletion from every possible device or backup. A visual candidate alone is not proof of an exact copy. See [security and limitations](docs/final/SECURITY_AND_LIMITATIONS.md).

## Repository layout

| Path | Contents |
| --- | --- |
| [`src/core_dsa/`](src/core_dsa/) | Custom data structures |
| [`src/file_scanning/`](src/file_scanning/) | Read-only traversal and file metadata |
| [`src/cryptography/`](src/cryptography/) | SHA-256 fingerprinting |
| [`src/ghost_copy_detection/`](src/ghost_copy_detection/) | Exact and visual matching; reference records |
| [`src/deletion_verification/`](src/deletion_verification/) | Scoped verification |
| [`src/resurrection_detection/`](src/resurrection_detection/) | Observation comparisons and reappearance detection |
| [`src/database/`](src/database/) | SQLite evidence storage |
| [`src/networking/`](src/networking/) | Authenticated storage agents and coordinator |
| [`src/frontend/`](src/frontend/) | Local REST API and dashboard |
| [`tests/`](tests/) | Automated unit and integration tests |
| [`docs/final/`](docs/final/) | Project report, DSA explanations, user guide and viva preparation |
| [`packaging/`](packaging/) | Release candidate generation and launchers |

## Build and run

Requirements: CMake 3.20+, a C++17 compiler, and the relevant build tools. Full functionality requires OpenSSL 3, SQLite 3.37+, image decoding dependencies (WIC on Windows; libpng and libjpeg on Linux), cpp-httplib and nlohmann-json. See the [technical guide](docs/final/TECHNICAL_GUIDE.md) for setup details and dependency versions.

### Linux

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/datarecall
```

### Windows (PowerShell, Visual Studio 2022)

```powershell
cmake -S . -B build -G "Visual Studio 17 2022"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\datarecall.exe
```

Choose the generator and dependency toolchain appropriate for your installation. Visual Studio 2022's generator requires CMake 3.21 or newer. To require full dashboard functionality, add `-DDATARECALL_REQUIRE_DASHBOARD=ON -DDATARECALL_REQUIRE_NETWORKING=ON -DDATARECALL_REQUIRE_DATABASE=ON -DDATARECALL_REQUIRE_IMAGE_DECODERS=ON` during configuration.

Run the DSA tests alone with:

```sh
ctest --test-dir build --output-on-failure -R '^datarecall[.]dsa[.]'
```

Add `-C Release` with a multi-configuration generator. The BK-tree suite belongs to the ghost-copy tests; run all suites to include it.

For the packaged synthetic demo and dashboard startup instructions, follow the [user guide](docs/final/USER_GUIDE.md) and [demonstration guide](docs/final/DEMONSTRATION_GUIDE.md). Use only synthetic data or storage explicitly authorized for testing.

## Testing

The Phase 10 release candidate passed 27 CTest suites on Linux GCC Debug and Release, Linux sanitizer builds, and Windows MSVC Debug and Release. The tests include data structure operations, scoped scanning, evidence persistence, authenticated loopback agents, REST API behavior, and browser integration.

- [Phase 10 CI results](https://github.com/waheedalidp/DataRecall/actions/runs/48591193611)
- [Testing report](docs/final/TESTING_REPORT.md)

The recorded CI results refer to the tested release-candidate commit. The Windows candidate is unsigned; no official release tag is required to review the source.

## Project documentation

- [Project report](docs/final/PROJECT_REPORT.md)
- [Data structures and algorithms](docs/final/DSA_EXPLANATION.md)
- [Architecture](docs/ARCHITECTURE.md)
- [Technical guide](docs/final/TECHNICAL_GUIDE.md)
- [Viva questions](docs/final/VIVA_QUESTIONS.md)
- [Dashboard](docs/DASHBOARD.md) and [distributed networking](docs/DISTRIBUTED_NETWORKING.md)
- [Requirements traceability](docs/final/REQUIREMENTS_TRACEABILITY.md)
- [Changelog](CHANGELOG.md) and [third-party notices](THIRD_PARTY_NOTICES.md)

DataRecall is designed for authorized, read-only verification. Keep private configurations, credentials, fingerprints, reference records, and evidence databases outside version control.
