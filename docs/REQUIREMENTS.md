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

## Requirements for later phases

- Inspect real files using read-only operations inside explicitly authorized storage roots.
- Communicate with multiple explicitly authorized storage servers and authenticate responses before using them as evidence.
- Report ghost copies, deletion verification, and resurrection only when backed by observations. Never generate fake verification results.
- Distinguish **Verified**, **Remaining**, and **Unknown**. Report authorization failures, read errors, unreachable hosts, and other coverage gaps.
- Never automatically delete personal files.
- Reuse the handwritten DSA classes and test how callers use them. Keep header declarations separate from source implementations and document complexity for new operations.
- Keep Windows and Linux support practical. Document platform differences and use portable code where possible.
