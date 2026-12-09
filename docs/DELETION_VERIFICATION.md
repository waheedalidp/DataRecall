# Phase 5 deletion verification

## Register a reference before removing the original

Run `datarecall register FILE --out RECORD.drr` on a file you authorize DataRecall to read. The guarded Phase 3 reader streams the file through OpenSSL SHA-256. With `--visual`, it also tries to capture a supported image fingerprint using the bounded Phase 4 decoder. `--name NAME` gives the record a display name. `--remember-path` stores the observed absolute path as provenance. The default omits the original path.

A reference record contains a random 128-bit identifier, a 64-character SHA-256 digest, byte size, capture time in Unix milliseconds, and local guarded-file provenance. If requested, visual capture records the versioned DCT algorithm and either a 64-bit fingerprint or a limitation explaining the missing visual evidence. It includes no original file contents. The small versioned text format uses fixed field order, bounded input of 16 KiB, checked decimal and hex fields, and hex encoding for free text. Records with unsupported versions, malformed or incomplete fields, or unrecognized perceptual algorithm identifiers are rejected. A failed requested visual capture can still save a usable SHA-256 record and returns exit code 2.

Registration requires a new `.drr` output path. It uses exclusive creation to preserve existing files. Linux creates records with owner-only permissions, subject to the host filesystem. Windows uses the destination folder's access controls. A failed write can leave an invalid partial record at the newly created destination. Keep records in a private local directory. The extension is ignored by Git. The format is neither encrypted nor authenticated, so use records from trusted provenance and retain their integrity independently where needed.

## Verify after the original is gone

```sh
datarecall register "approved/example.png" --out "private/reference.drr" --visual
datarecall verify "private/reference.drr" "approved/archive" "approved/second-folder" \
  --policy visual --known "approved/archive/registered-copy.png" --threshold 8
```

Use paths you explicitly authorize. Repeat `--known PATH` for more inventory entries. The verification reader opens the record directly. Saved-mode search does not read the recorded original path unless the caller supplies an authorized scope containing it. A matching file at that path counts as evidence, including a restored copy. The commands never remove files.

- **Exact** is the default policy. SHA-256 determines exact matches. This policy can use a record without a perceptual fingerprint.
- **Visual** combines exact and perceptual checks. It requires usable perceptual evidence and a supported decoder. Unresolved possible visual matches, failed decoding of relevant candidates, or a missing reference fingerprint make absence unknown unless exact evidence establishes a remaining copy. Hamming distance is a similarity measure and can produce false positives and false negatives. Supported formats, image bounds, and orientation behavior are in the [ghost-copy guide](GHOST_COPY_DETECTION.md).

## Decision rules and evidence

Each registered directory has a report-local scope ID, scope path, policy, timestamps for attempted checks, observed and successfully fingerprinted file counts, exact and possible visual matches, coverage issues, state, and explanation. Exact matches retain their known or newly discovered classification. An unstarted scope has no observation timestamps.

| Order | State | Evidence |
| --- | --- | --- |
| 1 | `REMAINING` | At least one exact matching file was observed. Other gaps remain visible. |
| 2 | `UNKNOWN` | No exact match was observed, and relevant evidence is incomplete, interrupted, or has an unresolved visual candidate. |
| 3 | `VERIFIED_ABSENT` | A completed check found no exact match and resolved all evidence required by the selected policy. |

The overall report applies the same precedence across the distinct registered scopes. A report with no scopes is unknown and has no percentage. The CLI requires a directory. The percentage is `verified-absent scopes / distinct registered scopes × 100`. It is a measure of scoped verification under one policy. It says nothing about permanent erasure or copies in other locations.

Repeated scope paths count once. On ordinary Windows filesystems, case aliases are combined when guarded handles establish the same directory identity. When that cannot be proven, the report records a coverage gap. Case-distinct names discovered within Windows scopes also prevent an absence claim. Windows consolidation uses case-insensitive location comparison, so ambiguous directories can make consolidated location counts a lower bound. Per-scope findings remain available. A parent and child directory supplied separately are distinct scopes, even when their file observations overlap. Consolidated findings count a match at the same location once and retain the exact result if observations disagree. Hard links and Windows aliases with different spellings beyond case may still appear as distinct locations.

Scanning remains a read-only observation of a live filesystem. Permission issues, skipped links, changing files, and cancellation can leave gaps. A completed scan observes only its registered scope at the time of the check. No result proves that hidden or unregistered copies are absent.

## DSA and complexity

The existing custom HashTable and DoublyLinkedList index exact matches. GeneralTree records directories. DFS keeps guarded directory handles and iterators while visiting descendants. A BKTree indexes visual fingerprints for threshold queries. Verification processes the registered roots in order to preserve their individual evidence. The scanner's existing Queue API remains available for queued caller requests.

For `B` bytes read, SHA-256 takes **O(B)** time and a fixed streaming buffer. Visual capture and decoding use bounded buffers per image. A directory traversal visits **O(E)** discovered entries, uses **O(H)** active frames at depth `H`, and can incur **O(D²)** directory-tree lookup work for `D` directories. The exact index has expected **O(1)** fingerprint lookup, with collision chains and duplicate-location checks influencing worst-case cost. A BK-tree query may visit every visual candidate and sorts the matches it returns. Work can repeat in overlapping scopes. Logical scope registration takes **O(S log S)** for `S` distinct ordinary roots, with additional guarded identity checks for Windows case-alias groups. Reports use space proportional to scope, issue and match observations, including their path text. Scope counts count registered directory checks, while exact and visual counts count consolidated locations.

## CLI status codes and testing

| Code | Register | Verify |
| --- | --- | --- |
| 0 | Record saved with the requested fingerprints | `VERIFIED_ABSENT` |
| 1 | Usage, input, or save error | Usage or record error |
| 2 | Record saved with SHA-256 and a requested visual capture limitation | `UNKNOWN` |
| 3 | — | `REMAINING` |
| 130 | Interrupted | Interrupted, with any completed observations preserved |

Use the CMake instructions in the README. Run `ctest --test-dir build --output-on-failure`. On Linux without CMake use `DATARECALL_REQUIRE_IMAGE_DECODERS=1 ./scripts/verify-phase5.sh` and use `./build/phase5/datarecall` for the examples. On Windows with a Visual Studio Release build, use `.\build\Release\datarecall.exe`.

## Proposed observation history for Phase 6

A future history interface can accept an immutable observation containing the reference ID, a stable caller-assigned scope key, authorized scope configuration, policy and algorithm versions, start and completion times, state, exact matching locations, visual candidates, and coverage gaps. Save the observation after verification completes or is marked interrupted. Compare chronologically ordered observations only when their scope and policy are comparable. An earlier complete `VERIFIED_ABSENT` and a later exact `REMAINING` observation can support reappearance. An earlier `UNKNOWN` cannot establish that transition. Phase 5 only produces the observations for this future interface.

## Viva questions

- How does a saved fingerprint support verification after the original is removed?
- Why does a remaining exact copy take precedence over an inaccessible directory?
- Why can a visual match make absence unknown?
- Why can two overlapping scopes contain one consolidated copy?
- Why is a percentage of verified scopes different from a percentage of files?
- What evidence would a future history module need to identify a reappearance?
