# Phase 7 SQLite evidence storage

## Build and run

DataRecall uses the official SQLite C API and requires SQLite 3.37 or later for strict tables. On Linux with Debian or Ubuntu, use the official `libsqlite3-dev` package. The Windows CI installs `sqlite3:x64-windows-static-md` through Microsoft's vcpkg, which builds the upstream SQLite amalgamation. CMake discovers SQLite through `FindSQLite3`. Specify `-DDATARECALL_REQUIRE_DATABASE=ON` when SQLite support is required. When SQLite is unavailable the previous file-backed commands remain available.

```sh
cmake -S . -B build -DDATARECALL_REQUIRE_DATABASE=ON -DDATARECALL_REQUIRE_IMAGE_DECODERS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

On Linux without CMake, use `DATARECALL_REQUIRE_IMAGE_DECODERS=1 ./scripts/verify-phase7.sh`. Store the database in a dedicated local directory. On Linux, create that directory with `mkdir -m 700 private`. On Windows, select a directory with private access controls. Replace executable and file paths in these examples with paths from your setup.

```sh
datarecall db init private/evidence.sqlite3
datarecall register approved/original.txt --out private/reference.drr
datarecall db import-reference private/evidence.sqlite3 private/reference.drr
datarecall db references private/evidence.sqlite3
datarecall db observe private/evidence.sqlite3 REFERENCE_ID approved/archive approved/backup
datarecall db history private/evidence.sqlite3 --reference REFERENCE_ID --limit 20 --offset 0
datarecall db events private/evidence.sqlite3 --reference REFERENCE_ID
datarecall db backup private/evidence.sqlite3 private/recovery.sqlite3
```

`db reference DATABASE REFERENCE_ID` looks up one reference. `db references` accepts `--sha256 DIGEST`, `--limit`, and `--offset`. `db history` and `db events` accept `--reference ID` and `--scope ID` as well as paging. `db events` lists confirmed and possible reappearances. `db history` includes other assessments. `db observe` accepts `--policy exact|visual`, `--threshold 0-64`, and repeated `--known PATH`. Every run requires explicitly authorized directory arguments.

The default page is 100 rows with a maximum of 500 and offset zero. Exit code 0 indicates the requested database operation completed. For an observation, each verification state is reported separately. Code 1 indicates an input, storage, integrity, or contention error. Code 130 indicates the verification was interrupted and the resulting evidence was saved.

## Relational schema

```mermaid
erDiagram
    REFERENCE_RECORDS ||--o{ RUNS : used_by
    REFERENCE_RECORDS ||--o{ OBSERVATIONS : identifies
    RUNS ||--|{ OBSERVATIONS : records
    SCOPES ||--o{ OBSERVATIONS : describes
    OBSERVATIONS ||--o{ EXACT_LOCATIONS : contains
    OBSERVATIONS ||--o{ VISUAL_LOCATIONS : contains
    OBSERVATIONS ||--o{ COVERAGE_GAPS : records
    OBSERVATIONS ||--|| EVENT_ASSESSMENTS : yields
    OBSERVATIONS o|--o{ EVENT_ASSESSMENTS : absence_baseline
    SCHEMA_INFO {
        integer singleton PK
        integer version
    }
```

| Table | Key and evidence |
| --- | --- |
| `schema_info` | Singleton version. The SQLite application ID and user version also identify the format. |
| `reference_records` | Reference ID, SHA-256, optional name and perceptual fingerprint, original-path option, provenance, capture time, size, and capture limitation. Multiple IDs can share a SHA-256. |
| `scopes` | Stable scope ID and normalized directory configuration. These entries record scope evidence. Each future scan still needs caller authorization. |
| `runs` | Random run ID, reference, start and completion Unix milliseconds, policy, state, interruption, and source. |
| `observations` | Internal chronological sequence and stable observation ID. Foreign keys enforce the reference digest, distinct scope and run policy. Includes directory identity, timestamps, state, and visual settings. |
| `exact_locations`, `visual_locations`, `coverage_gaps` | Ordered child evidence keyed by observation and ordinal. Visual locations record Hamming distance. |
| `event_assessments` | Assessment keyed by observation. Reappearances link to their absence baseline. A unique index limits each baseline to one confirmed and one visual episode. |

SHA-256 is lowercase hex. Perceptual fingerprints, unsigned file sizes, and unsigned filesystem IDs use 16 hexadecimal characters, including the full 64-bit range. This avoids signed SQLite integer overflow. Unix milliseconds stay in checked INTEGER fields.

## Transactions, path safety, and limits

RAII closes connections and statements and rolls back unfinished transactions. A verification scan runs before its short database write transaction. `BEGIN IMMEDIATE` serializes writers. The transaction validates timestamps and references, inserts a run and related evidence, and evaluates the Phase 6 timeline against indexed observations. A failed insert rolls back the whole batch. Readers use separate connections and read transactions. SQLite handles locking with a bounded busy timeout. Positive exact evidence stays visible alongside coverage gaps.

Application values use bound prepared-statement parameters. SQL text is fixed or selected from program-defined fragments. The wrapper checks the application and schema versions and expected SQL definitions, enables foreign keys and defensive mode, and disables untrusted schema features, views, triggers, and attached databases. Loaded rows are type-checked and validated against DataRecall's evidence rules.

Use a dedicated private local directory with guarded ancestors. The application rejects symlinks and reparse points for the directory and evidence files. Linux checks owner-only permissions and single links on database files. Windows inherits the directory ACL. SQLite uses rollback journal mode. Existing WAL and shared-memory sidecars are rejected, and rollback journals are checked with the database path. The wrapper uses SQLite's no-follow flag, in-memory temporary storage and a bounded cache. Protect the directory from other processes running under your own account. Journal cleanup remains SQLite's responsibility.

The default bounds include 16,384 database pages, 500 rows per page, 20,000 rows for a full store load or one timeline comparison, 4,096 observations per transaction, and a 300 ms busy timeout. The C++ `db::Limits` object supports tuning within validated ranges. The database can hold more than 4,096 observations. The Phase 6 snapshot retains its 4,096-total limit. Larger stores use paging. A comparison that exhausts its budget fails the transaction and reports the currently scanned evidence separately.

Database files and their journal sidecars are ignored by Git. They contain sensitive fingerprints, paths, and observations. SQLite files are unencrypted. A record can be deliberately changed by someone who controls the database, so preserve evidence integrity separately when needed. Original file contents are never stored.

## Legacy migration and private recovery

Import each required `.drr` reference with `db import-reference`, then import a `.drh` snapshot with `db import-history DATABASE HISTORY.drh`. Both formats are validated by their original readers. The imported observation ID, reference ID, digest, scope, timestamps, settings, and evidence are preserved. The old format has no run ID, so each imported observation receives a new run ID marked as legacy. Assessments use the shared Phase 6 rules against the combined chronological timeline. Existing comparable observations in the destination can affect the assessment of an imported observation. No source evidence is rewritten.

An ID conflict, missing or different reference, duplicate observation, or incompatible import order rejects the transaction. Start with an empty initialized database when recovering a standalone legacy timeline. Legacy source files are left in place.

Use `db backup SOURCE DESTINATION.sqlite3` with a new path in a private directory. The SQLite online backup API creates a consistent copy. Reopen the copy using `db references`, `db history`, and `db events` to verify recovery. A failed backup can leave a new incomplete file. Existing backup files are kept.

## DSA, queries, and benchmark

The scanner retains the manually implemented HashTable and DoublyLinkedList for exact locations, GeneralTree and DFS for traversal, and BKTree for perceptual similarity. Phase 6's local timeline still uses its custom hash and linked-list index. The SQLite implementation calls the same classifier and supplies earlier observations lazily from its composite reference/scope index. SQLite's internal B-tree indexes are separate from the project's manually implemented DSA classes.

A primary-key or indexed timeline seek typically takes logarithmic index work plus returned rows. Offset pagination can visit earlier rows proportional to the offset. Hydrating an observation also retrieves its bounded child evidence and assessment. A reappearance comparison can read every observation in the affected timeline in the worst case, up to its configured limit. Typical append memory is bounded by the batch, returned evidence, one prior record at a time and SQLite's cache. A bounded full load retains all requested observations in memory. Event filtering can inspect non-event entries before a page is filled.

The benchmark uses 100, 1,000, and 4,000 synthetic observations across two scopes. It times creation through the first batch, appending 10 observations, full reopening and load, and a page of 20 rows for one reference and scope. The snapshot must load before filtering. SQLite hydrates persisted assessments for its page. The benchmark verifies event types and absence IDs for writes, ordered IDs for full reads and the selected page. It measures one local run per size with optimized GCC. Results depend on the filesystem, caches, data distribution, compiler, and transaction settings.

Measured on Linux with GCC `-O2` and SQLite 3.46.1. Timings are milliseconds. File sizes were measured after each store closed.

| Observations | Store | Create and load first batch | Append 10 | Full load | Filtered page | Bytes |
| ---: | --- | ---: | ---: | ---: | ---: | ---: |
| 100 | Snapshot | 2.036 | 1.575 | 0.382 | 0.443 | 41,043 |
| 100 | SQLite | 15.082 | 3.262 | 2.373 | 1.270 | 221,184 |
| 1,000 | Snapshot | 8.698 | 12.078 | 2.251 | 2.740 | 409,593 |
| 1,000 | SQLite | 115.837 | 4.172 | 20.994 | 1.228 | 1,228,800 |
| 4,000 | Snapshot | 82.319 | 65.712 | 9.305 | 10.150 | 1,638,093 |
| 4,000 | SQLite | 526.253 | 4.694 | 81.683 | 1.345 | 4,562,944 |

SQLite was faster for the 10-record append and filtered page at 1,000 and 4,000 records. The snapshot was faster for initial creation and full loads, and used less disk space at every size. Initial SQLite creation includes schema creation and saving a reference. Run `benchmark_database` from the build directory to repeat the comparison.

## Viva questions

- Why do reference IDs remain distinct when SHA-256 values are equal?
- How do bound parameters protect unusual display names from being interpreted as SQL?
- Which rows must roll back if an observation conflicts with previously stored evidence?
- Why can a composite index help a filtered page but leave a full load expensive?
- What is the difference between SQLite's B-tree and DataRecall's BKTree?
- What does a backup preserve, and what protection does the local database still need?

## Phase 8 schema revision

A coordinator or agent validates the exact Phase 7 schema before adding networking tables in one transaction and setting `PRAGMA user_version=2`. The original `schema_info` row remains the revision marker for the unchanged local schema. `remote_evidence` references `reference_records(id,sha256)` and contains one unique correlated request, pin, scope, request timing, evidence document or failure, and assessment per check. The `remote_timeline` index begins with agent ID, scope key and reference ID. `agent_replay` stores each recently accepted request ID and `agent_clock` tracks the durable clock watermark. Run `db init` before first use and keep coordinator and agent databases separate. The same `db backup` command supports migrated databases. See [Distributed Networking](DISTRIBUTED_NETWORKING.md).

## Phase 9 dashboard queries

The dashboard uses bounded history pages and a validated run ID filter to rebuild local reports. The default CLI ordering remains chronological. Dashboard checks call the same transactional append API and use the same event comparison rules. Remote evidence retains the Phase 8 schema. See the [dashboard guide](DASHBOARD.md).

## Phase 10 distributed report grouping

Dashboard startup migrates to schema version 3. Two tables link saved run IDs to validated remote request IDs in order. The association and the evidence commit together. Older v2 rows remain history entries with their original identity and timestamps. The prior schema remains readable by this application. Use db backup before opening the same database in the upgraded dashboard. [Technical guide](final/TECHNICAL_GUIDE.md).
