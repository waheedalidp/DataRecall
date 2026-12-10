# Technical guide

## Layers and entry points

| Layer | Location | Responsibility |
| --- | --- | --- |
| Data structures | src/core_dsa | Seven custom C++ classes and traversal building blocks |
| File evidence | src/file_scanning, src/cryptography | Authorized DFS, guarded handles and streaming SHA-256 |
| Copy and deletion checks | src/ghost_copy_detection, src/deletion_verification | Exact index, bounded image decode, perceptual match, coverage and status |
| Timeline | src/resurrection_detection | Compare validated observations and classify reappearances |
| Durability | src/database | Bound prepared SQL, SQLite transactions, schema checks and backup |
| Agents | src/networking | Pinned mutual TLS, replay protection, scope mapping and remote evidence |
| Presentation | src/frontend | Local login, REST, FIFO jobs, embedded offline browser assets, SVG lineage and export |
| Packaging | packaging, .github/workflows/phase-3.yml | Tested Release binaries, deterministic archive ordering, version and checksum metadata |
| Verification | tests, tests/release | Independent DSA, guarded filesystem, DB, mTLS, REST, Playwright and extracted bundle checks |

A request crosses three boundaries. The browser submits approved IDs to the authenticated local API. The C++ verifier opens approved filesystem roots or asks an explicitly enrolled agent. SQLite commits validated observations. The browser renders saved evidence as text.

## Build and verify

Use C++17, CMake 3.20 or later, the project dependencies, Python with Playwright, and a Chromium installation. The review workflow pins cpp-httplib 0.70.0 for both OS targets, uses official platform development packages, and configures required feature flags. Run the existing command line tools with help in README. Examples use a Release build. Add the vcpkg toolchain and -C Release for the Visual Studio generator.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDATARECALL_REQUIRE_IMAGE_DECODERS=ON -DDATARECALL_REQUIRE_DATABASE=ON -DDATARECALL_REQUIRE_NETWORKING=ON -DDATARECALL_REQUIRE_DASHBOARD=ON -DDATARECALL_REQUIRE_BROWSER_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The schema stays compatible with v1 local and v2 remote databases. The dashboard adds v3 tables for durable distributed report grouping. The run identifier and links to remote request IDs commit in the same transaction as evidence. Individual prior remote evidence remains queryable. It has no historical grouping unless previously recorded. Make a private backup with db backup before upgrading. Phase 9 executables reject the new schema version.

The phase workflow checks out the exact PR head SHA. It builds Debug and Release, verifies complete CTest suites, and hashes and archives the binary from that tested Release directory. The platform checks extract the archive, compare the executable to the tested binary, verify required runtime loading and run the demo through the launcher. The archive generator stabilizes metadata and path order given the same input bytes and source epoch. A byte-for-byte identical rebuild across unrelated compiler/container versions is outside that guarantee.

Further implementation details live in the [architecture](../ARCHITECTURE.md), [SQLite](../DATABASE.md), [protocol](../DISTRIBUTED_NETWORKING.md) and [dashboard](../DASHBOARD.md) guides.
