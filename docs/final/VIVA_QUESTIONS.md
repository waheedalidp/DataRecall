# Viva questions and answer cues

| Question | Answer cue |
| --- | --- |
| Why explicit authorized scope IDs? | The operator defines the filesystem boundary in trusted config. Browser and agent requests select IDs. |
| Why stream SHA-256? | File size can greatly exceed memory. Read bounded chunks while checking metadata stability. |
| Why can't a perceptual match prove exact identity? | It summarizes visual features and uses a distance threshold. Different images may collide. |
| What is a ghost copy? | Matching content outside the supplied known-location inventory within the observed scope. |
| When is a scope unknown? | Missing, inaccessible, interrupted or untrusted observations, or unresolved visual candidates. |
| How is a reappearance confirmed? | Comparable authorized absence, followed by a later exact match under the same reference and scope conditions. |
| Why are SQLite writes transactional? | Evidence, event state and grouping should persist together or roll back. |
| How does a graph help? | It describes the evidence relationships. Direction, travel and copying cause are outside that evidence. |
| What does unprivileged CI add? | A permission denial testcase can exercise actual access failure. |
| Why require an overall HTTPS deadline? | A slowly progressing peer could keep an inactivity-based connection open for a long time. |
| Why is the PriorityQueue excluded from active scheduling? | FIFO suits explicit checks in request order. The heap is separately tested and retains its coursework purpose. |
| How are packaged binaries tested? | CI tests Release, archives those bytes, compares extraction with the tested executable, and runs the extracted launcher. |
| What prevents report overclaim? | Every report names the reference, policy, scopes, time and unresolved gaps. |
