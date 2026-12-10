# Phase 8 distributed verification

DataRecall compares saved fingerprints across explicitly enrolled storage agents. An operator configures each process, including the client certificate that can request verification and the scope IDs it can check. The coordinator connects to fixed loopback ports and sends named scope IDs. Only the agent maps an ID to a filesystem directory. The scanner keeps its existing read-only filesystem guards. The feature has no upload, download, remote deletion, shell, discovery, scheduler, or public listener.

```mermaid
flowchart LR
    Ref[Saved SQLite reference] --> C[Coordinator]
    C <-->|HTTPS with mutual TLS| A[Storage agent]
    A --> Scope[Operator-authorized directory]
    A --> Replay[Private request ledger]
    C --> Evidence[Private SQLite evidence]
```

## Protocol and trust

Version 1 uses HTTPS with strict JSON objects from nlohmann-json. Both peers validate certificates with OpenSSL against their explicitly configured trust files and compare the DER certificate SHA-256 to an enrolled pin. Agent certificates require the IP SAN `127.0.0.1`. Give each agent a separate certificate and key with server authentication usage. Give the coordinator a separate certificate and key with client authentication usage. TLS 1.2 is the minimum. TLS session tickets, session caching, early data, redirects and wire compression are disabled or rejected by the networking module. Verify the agent name, scope and request ID on every verification response before accepting any evidence. Certificate rotations require explicit enrollment updates, and a changed certificate pin breaks timeline continuity.

| Endpoint | Request | Response |
| --- | --- | --- |
| `GET /v1/health` | Mutual TLS | Version, agent ID and readiness |
| `GET /v1/scopes` | Mutual TLS | Agent ID, configured scope IDs and visual capability |
| `POST /v1/verify` | Version, target agent and scope IDs, random 128-bit request ID, send timestamp, policy, threshold, reference ID and minimized fingerprints | Correlated observation, including coverage and guarded directory identity, or a structured error |

Agent-side known locations come from the agent config. The coordinator sends only the reference ID, SHA-256 and any requested available perceptual fingerprint and algorithm. Responses contain path metadata, exact-match classification, visual candidate distances, and coverage gaps. They contain no file bytes. HTTP and TLS success establish communication. They provide no guarantee that an agent is uncompromised or that its assertions are true. An authenticated operator can intentionally change the agent's files or evidence.

Requests are limited to 16 KiB and responses to 128 KiB. JSON has a nesting limit and rejects duplicate keys, unsupported versions and unexpected fields. Each coordinator invocation checks up to 64 configured scopes across at most 16 agents, serially. Each agent serves one worker with up to eight queued connections. The scanner checks a configurable 1–30 second cooperative deadline. The client has 3-second connect and write timeouts. Health and scope listings use a 3-second read timeout. Verification uses a 33-second read timeout. Newer cpp-httplib releases also enforce a 37-second overall HTTP deadline. With cpp-httplib 0.18 the read timeout is an I/O timeout, and a peer trickling headers can extend the wall-clock wait. OS file operations may also outlast cooperative cancellation. Ctrl+C asks the coordinator to cancel. An already running call may take until its transport deadline to return. No interrupted or failed check supplies verified absence.

The agent accepts timestamps at most 60 seconds old or up to two seconds ahead. It durably reserves each accepted request ID before scanning. The ledger keeps up to 4,096 recent IDs, rejects repeats after restart, and refuses clock rollback behind its last accepted wall clock. The configured ledger must be dedicated to the agent and retained across restarts. Restoring an old copy or deleting the ledger loses replay history. Keep certs, keys, config and database outside all scanned directories. Protect the containing directory using mode 0700 on Linux or private ACLs on Windows. Control access to the TLS trust file and pins through an independent, authorized channel.

## Results and durable evidence

- **REMAINING** means an authorized check observed an exact match, even if it found other coverage gaps.
- **UNKNOWN** means the coordinator could not validate evidence, the agent could not complete the relevant checks, or a visual candidate needs review.
- **VERIFIED_ABSENT** means the selected policy completed for that scope without a matching candidate or relevant coverage gap.

The aggregate prefers **REMAINING**, then **UNKNOWN**, then **VERIFIED_ABSENT**. A derived scope ID hashes the enrolled agent ID, certificate pin and local scope ID. Two agents named in distinct enrollments can both have a scope called `shared`. Scans of overlapping directories are separate observations and may report the same copy in more than one scope. The program does not compute a cross-scope unique file count, global deletion percentage or secure erasure claim.

A transactional migration extends a verified Phase 7 database to SQLite `user_version=2`. Local evidence and its chronology remain separate. The remote table records unique request and observation IDs, the configured agent ID and pin, scope, reference foreign key, coordinator request times, agent observation times, evidence or failure, and the Phase 6 assessment. The exact validated observation JSON stores paths, guarded identity and coverage. Replayed observation IDs are rejected as evidence and recorded as unknown attempts. The replay ledger is in a separate SQLite file on the agent.

The coordinator requires non-overlapping coordinator request windows and increasing agent observation times for comparable timeline rows. It bounds plausible agent times using its request window and two seconds of skew. An implausibly timed absence is reported as unknown. The Phase 6 comparator also checks the scope's normalized configuration, filesystem identity, fingerprint and policy. Re-enrollment, mismatched evidence and ambiguous clocks suspend historical classification. A confirmed episode can bridge a recorded outage while flagging the gap. Repeated exact observations after the same baseline are classified as still present. The interval covers two observed states and does not assign a cause, source or exact time.

The custom Queue schedules explicit jobs. The custom HashTable indexes configured agent names, with one value per name in its linked list. The scanner retains its DFS and general tree, exact hash table and linked lists, and BK-tree for visual candidates. For `J` checks and `A` agents, scheduling uses O(J + A) space and expected O(J + A) hash and queue operations, with linear worst-case chained lookup per job. TLS and scan time dominate. Scanning reads O(B) bytes across accessible files totaling B bytes, plus directory traversal and optional image work. SQLite seeks an agent/scope/reference index range and reads at most 257 candidate rows, O(log R + K) index work for R rows and K visited candidates, plus JSON parsing proportional to their bytes. Appends hold at most one bounded batch in application memory. History shows a bounded latest page.

## Run the synthetic demonstration

Use CMake 3.20+, a C++17 compiler, OpenSSL 3, SQLite 3.37+, cpp-httplib 0.18+ with OpenSSL enabled (MIT), and nlohmann-json 3.11+ (MIT). On Debian 13 the development packages are `libssl-dev libsqlite3-dev libcpp-httplib-dev nlohmann-json3-dev libpng-dev libjpeg62-turbo-dev`. On Windows use vcpkg `sqlite3`, `cpp-httplib[core,openssl]` and `nlohmann-json` with the same MSVC triplet. Windows image decoding uses WIC. Building the integration tests also requires Python 3.8+ and the OpenSSL CLI.

```sh
cmake -S . -B build -DDATARECALL_REQUIRE_NETWORKING=ON -DDATARECALL_REQUIRE_DATABASE=ON -DDATARECALL_REQUIRE_IMAGE_DECODERS=ON
cmake --build build --parallel
ctest --test-dir build -V -R datarecall.network
```

With MSVC add the vcpkg toolchain path at configure time and use `--config Debug` for the build and `-C Debug` for CTest. The loopback suite generates its own temporary CA and leaf certificates, starts two real agent processes, runs the coordinator as a separate process and cleans the test fixture. On Linux, the suite observed one known exact copy, verified absence on the second agent, then reported the second agent as unknown after shutdown. Restart and a restored synthetic copy produced one confirmed reappearance with a recorded evidence gap. The reopened database contained eight checks before two additional visual requests. Both the resized PNG and recompressed JPEG requests returned visual candidates and unknown.

For a manual run, copy the example configs in [docs/examples](examples/) into a private directory and name them `demo.agent.json` and `demo.coordinator.json`. Replace every placeholder with an absolute path or actual enrolled ID or pin. Use a private CA and local certificates with the usages above. `openssl x509 -in CERT.pem -noout -fingerprint -sha256` prints the certificate pin. Remove colons and convert letters to lowercase for each config. Use exact policy with threshold 0 or visual policy with an explicit threshold between 0 and 64. Capture a visual reference with `register --visual` when selecting visual policy. Use UTF-8 JSON and ASCII credential paths on Windows for OpenSSL filename compatibility.

```sh
datarecall db init PRIVATE/agent-replay.sqlite3
datarecall db init PRIVATE/coordinator.sqlite3
datarecall register SYNTHETIC_FILE --out PRIVATE/demo.drr
datarecall db import-reference PRIVATE/coordinator.sqlite3 PRIVATE/demo.drr
datarecall agent serve --config PRIVATE/demo.agent.json
```

Set the coordinator's reference to the ID printed by registration. In another terminal run these commands.

```sh
datarecall coordinator status --config PRIVATE/demo.coordinator.json
datarecall coordinator verify --config PRIVATE/demo.coordinator.json
datarecall coordinator history PRIVATE/coordinator.sqlite3
```

The verify exit codes are 0 for scoped absence, 2 for remaining, 3 for unknown and 1 for an invalid invocation or local failure. Status returns 0 when the configured agents and scopes respond, 3 on a failed check and 1 for invalid configuration. Use `datarecall db backup` for a private coordinator backup. Do not put PEM files, real configs, histories, databases or console logs in Git.

## Future authorized Windows and Linux VM demo

Use a Windows coordinator and a Linux VM that you administer on an isolated private network. Keep the DataRecall agent bound to loopback. If you already have an authorized SSH service and an independently verified host key, forward a local loopback port to the VM's loopback agent port using the operating system's SSH client in forwarding-only mode (`ssh -N -L 127.0.0.1:8443:127.0.0.1:8443 VM_ACCOUNT`). Configure only synthetic scope data and the pre-enrolled certificates. The tunnel transports the application's mutually authenticated TLS without terminating it. Close the tunnel after the demonstration. This is a deployment guide. The automated test uses one machine and does not exercise a physical second device or VM.

## Future dashboard interface

The CLI calls `Coordinator::status()`, `Coordinator::verify()` and paged `RemoteStore::history()`. A future local dashboard can call the same services, expose scope states together with their coverage and timestamp evidence, and keep certificate enrollment and scan initiation explicit. Network traffic stays in the coordinator and agent processes. A dashboard should never expose SQLite files or PEM material to a browser.

## Viva questions

1. How does a pinned TLS certificate differ from the matching file's SHA-256?
2. Why do an outage and a possible visual match produce unknown?
3. What prevents the same request from being accepted across an agent restart?
4. Why do coordinator and agent time checks both matter for reappearance?
5. Why can identical scope labels on two agents represent separate authorized locations?

## Phase 9 coordinator use

The dashboard wraps the coordinator and displays authenticated health separately from verification evidence. Dashboard remote verification requires the cpp-httplib overall client deadline and streaming response APIs. Older builds keep local dashboard features and explicit agent health checks. TLS credentials and replay ledgers remain in C++. See the [dashboard guide](DASHBOARD.md).
