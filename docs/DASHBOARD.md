# DataRecall dashboard

The dashboard shows real evidence from DataRecall's C++ scanner, verifier, SQLite store and authenticated coordinator. It works offline after the dependencies are installed. The executable embeds its HTML, CSS and JavaScript. Its browser interface uses the versioned REST API over loopback.

## Build and open

Install the Phase 8 dependencies in the [networking guide](DISTRIBUTED_NETWORKING.md). Playwright and Chromium are development dependencies for the browser suite.

```sh
cmake -S . -B build -DDATARECALL_REQUIRE_DASHBOARD=ON -DDATARECALL_REQUIRE_NETWORKING=ON -DDATARECALL_REQUIRE_DATABASE=ON -DDATARECALL_REQUIRE_IMAGE_DECODERS=ON
cmake --build build --parallel
```

On MSVC, configure with the vcpkg toolchain for SQLite, nlohmann-json and TLS-enabled cpp-httplib. Add `--config Debug` to the build. The executable is typically `build/Debug/datarecall.exe`.

1. Create a private application directory. On Linux use mode 0700. On Windows use private ACLs.
2. Copy [the example config](examples/phase9-dashboard.example.json) into that directory as `demo.dashboard.json`. Replace the database path, approved input paths and authorized directory paths with absolute paths. On Windows use forward slashes in JSON or escape backslashes. Keep configurations, keys and databases away from scanned directories.
3. Leave `coordinator` as `null` for local use. For enrolled agents, set it to the absolute path of an existing private Phase 8 coordinator config. The dashboard uses its own database and the reference selected for each check. Enrollments and credentials stay in C++.
4. Start the dashboard and leave its terminal open.

```sh
datarecall dashboard serve --config PRIVATE/demo.dashboard.json
```

5. Open the exact `http://127.0.0.1:PORT/` URL from the terminal. Enter the separately printed passcode. The dashboard initializes a database as needed.
6. Use **References** to register an approved file or import an approved .drr. Select a reference, authorized scope IDs and policy in **Ghost copies** or **Verification**, then confirm the selection.
7. Open **Reports** to print or save the verification report as a PDF. Stop the server with Ctrl+C. A restart issues a fresh passcode and retains verification evidence in SQLite.

## Pages and evidence

| Page | Actual source and meaning |
| --- | --- |
| Overview | SQLite references and recent observations, plus configured agent and scope counts. The percentage belongs to the displayed local run and policy. Recent match counts cover observations in the visible window. |
| References | Paged SQLite records with name and fingerprint filtering on the current page, capture time, provenance and optional perceptual fingerprint. The registration and import forms accept approved config IDs. |
| Ghost copies | The existing saved-fingerprint search reached through the C++ verifier. Exact locations, possible visual locations and coverage gaps appear separately. Search results are retained in memory. |
| Verification | Real local or enrolled-agent checks under the selected policy. A bounded FIFO worker publishes queued, running, completed, failed and cancelled states. |
| Resurrection | Newest-first local or remote observations and assessments. A reference filter and event-only view are available. Reappearances with a prior absence display the two observation IDs, interval and recorded gaps. Remote filters apply to bounded history pages. |
| Storage agents | Explicit enrollment and scope IDs. Health checks are user-initiated. Last successful communication comes from the current server's health checks or recent authenticated verification evidence. |
| Data lineage | A keyboard-accessible SVG graph of references, scopes, observations and matches. Edges are undirected observations of a check or match. |
| Reports | A run-scoped printable report lists evidence, states, coverage gaps and limitations. Saved local runs also support JSON download. |

The desktop layout uses side navigation. Tablet and mobile layouts reflow navigation, cards and tables. Large SVG graphs scroll within their panel. A mobile viewport uses the same loopback service and platform filesystem guards.

## REST API version 1

POST requests require the exact local Origin and application/json. Protected calls require the session cookie. Protected POST requests also require the X-DataRecall-CSRF token returned by the session endpoint. Success responses are JSON, and failures include a bounded error message.

| Method and path under /api/v1 | Operation |
| --- | --- |
| GET, POST /session | Retrieve the session CSRF token or sign in with a passcode. |
| POST /logout | End the session. |
| GET /summary | Reference count, configuration counts, latest local run and recent local and remote activity. |
| GET /scopes | Approved reference input IDs, local and remote scope IDs, and remote verification capability. |
| GET /references?offset=0 | Return a 20-item reference page. |
| POST /references | Register or import an approved input ID. Supply name and visual for capture. Import uses an empty name and visual=false. |
| POST /jobs | Submit operation, reference, scopes, policy, threshold and confirmed=true. Operations are ghost, verify, remote, and status. A status request uses empty reference and scope selections. |
| GET /jobs?id=ID | Read a retained job status and available result. |
| POST /cancel | Request cancellation by job ID. |
| GET /history, /events | Page via offset, select local or remote via source, and optionally filter by reference ID. |
| GET /reports | Return the latest saved distributed run ID. |
| GET /agents | Return enrollments, health and recent stored verification evidence. |
| GET /lineage | Return the bounded graph from the selected history page and source. |
| GET /report?id=ID&format=json | Retrieve or download a saved local or distributed verification run. |

The exact loopback Host is checked on every request. Cross-site browser requests and unexpected Origins are rejected. Independent OpenSSL-backed session and CSRF tokens expire in eight hours or on restart. Session cookies are HttpOnly and SameSite=Strict. Local HTTP relies on the host OS to protect loopback traffic and the terminal passcode. Same-account processes, untrusted browser extensions, and other applications sharing the loopback host are outside this trust boundary.

CSP, frame denial, no-store caching, typed JSON and exact static routes restrict the browser surface. Filenames and graph labels are inserted using text DOM methods. The frontend keeps no credentials or evidence in localStorage. The API has limits of 16 KiB for requests and 2 MiB for responses. Login rate limiting, bounded HTTP workers and a bounded FIFO queue limit repeat work.

Storage agents still use Phase 8 mutual TLS. Dashboard remote verification requires the HTTP client's overall deadline and streaming response APIs. Older supported libraries can run local checks and explicitly requested health checks with I/O timeouts. Cancellation can wait for an active filesystem operation or a transport deadline.

Local verifications and authenticated agent evidence persist in SQLite. Ghost searches, job status and active health checks are process-local. Remote per-scope history survives restart. New distributed reports store their run-to-evidence association and can reopen after restart. Saved local reports can also be reconstructed. Reports describe the scope, policy and observation time. Exact evidence can coexist with coverage gaps. Visual candidates require review.

## Algorithms and tests

The custom Queue schedules explicit jobs. Existing scanner paths use DFS, GeneralTree, the exact HashTable and DoublyLinkedList, and the perceptual BKTree. The lineage API uses the custom Graph to build and traverse evidence relationships. Linked-list vertex lookup can cost O(V) per insertion or edge lookup. Rendering is O(V + E) over the bounded graph, with at most 96 vertices. Dashboard jobs run FIFO.

The required CI build enables DATARECALL_REQUIRE_DASHBOARD and DATARECALL_REQUIRE_BROWSER_TESTS. Use DATARECALL_CHROMIUM to select a compatible system Chromium. Set DATARECALL_SCREENSHOTS to a private output directory when capturing the synthetic desktop and mobile demonstration.

```sh
ctest --test-dir build -V -R datarecall.dashboard
```

The browser scenario registers a synthetic PNG, discovers exact and visual matches, records absence and later reappearance, checks a real authenticated agent, inspects lineage, renders a PDF, downloads JSON and reopens evidence after restart. It exercises desktop, tablet and mobile widths.

### Viva questions

- Why does the REST API accept configured scope IDs instead of filesystem paths?
- How do Origin checks, Host checks and CSRF tokens address different browser risks?
- How does the verifier preserve exact evidence alongside coverage gaps?
- Why does an observed matching relationship in the graph convey less information than a proven transfer?
- Which data remains in memory and which evidence survives a restart?
