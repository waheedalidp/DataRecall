# DataRecall development rules

- Work only on the phase the user authorizes. Phase 10 covers final integration, defensive hardening, release candidates and university documentation. Preserve features and tests from Phases 1 through 9. Wait for owner approval before tagging or publishing an official release.
- Use standard C++17 and CMake. Support Windows and Linux where practical, and document platform-specific assumptions.
- Follow object-oriented design for components with state or behavior. Put class declarations in headers and implementations in source files.
- Implement the core data structures manually as classes in the appropriate later phases. Document their invariants and time and space complexity.
- Handle failures explicitly. Add or update automated tests for new behavior, and report the actual build and test results.
- Use real file observations and authenticated responses from explicitly authorized storage servers for verification. Never generate fake verification results.
- Scan only explicitly authorized directories and endpoints. Keep scanning read-only and never automatically delete personal files.
- Distinguish **Verified**, **Remaining**, and **Unknown** in storage results. Record scope, time, and evidence, and report incomplete checks as **Unknown** unless there is positive evidence of a remaining copy.
- Document important architectural decisions and keep the scope and roadmap accurate.
- Keep dependencies to a minimum. Obtain permission before installing software and keep edits within the project workspace.
- Use generated synthetic files during development and testing. Keep file contents, private paths, saved reference records, observation histories, evidence databases, fingerprints, and scan logs out of Git history and external services.

- Bind storage agents to loopback. Use explicit certificate pinning and mutually authenticated TLS. Keep real agent configurations, PEM credentials and remote evidence outside Git.

- Keep the dashboard loopback-only. Require authenticated same-origin access and approved reference or storage IDs. Keep verification and persistence in C++.
