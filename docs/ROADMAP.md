# Roadmap

| Phase | Scope |
| --- | --- |
| 1. Project foundation | C++17 and CMake scaffold, terminal welcome, smoke test, and project documentation. |
| 2. Core DSA engine | Handwritten queue, list, hash table, graph, general tree, and priority queue with synthetic tests. |
| 3. Real file scanner and SHA-256 fingerprinting | Scan a caller-authorized directory read-only, record metadata, stream exact file fingerprints, and group identical fingerprints within that scan. |
| 4. Ghost Copy Detection | Compare exact fingerprints against a known-location inventory and use DCT fingerprints for possible PNG and JPEG matches. |
| 5. Deletion Verification | Register saved fingerprints and verify matching evidence across explicitly authorized local scopes. |
| 6. Resurrection Detection | Persist local observations and detect confirmed or possible reappearances using comparable scope evidence. |
| 7. Database integration | Store references, verification runs and evidence in SQLite with legacy import and local backup. |
| 8. Distributed networking and authenticated storage agents | Connect to explicitly approved authenticated storage servers. |
| 9. Mobile-friendly dashboard | Present scope, evidence, and coverage in a responsive interface. |
| 10. Final integration and security testing | Verify the complete workflow and its security boundaries. |

Phases 1 through 9 are implemented. Phase 10 requires explicit authorization.
