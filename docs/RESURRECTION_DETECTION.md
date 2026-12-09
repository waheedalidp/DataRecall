# Phase 6 observation history and reappearance detection

## Observe an authorized scope

Create a private local directory for history, preferably outside the directories being checked. Use a saved Phase 5 reference and pass the directories you explicitly authorize.

```sh
datarecall observe private/reference.drr approved/archive approved/backup --history private/checks.drh
datarecall history private/checks.drh
datarecall events private/checks.drh
```

The default is exact-content verification. Use `--policy visual --threshold 8` to require the visual policy and repeat `--known PATH` for inventory entries. An observation invocation performs one verification, stores the scope observations, and reports the corresponding assessments. No background scans are scheduled. A zero exit status means the history transaction completed, with each scope's verification state printed separately. Code 1 indicates usage or storage failure. Code 130 indicates interruption with completed evidence retained when the transaction succeeds.

`history` lists the stored observations. `events` shows assessments for observations containing evidence of a match. `STILL_PRESENT` describes separate exact observations without an intervening verified absence. It does not imply continuous observation.

## How an observation becomes an event

Each scope observation includes a random ID, saved reference ID and SHA-256, stable scope identifier and directory configuration, guarded directory identity where available, verification policy and visual algorithm, fingerprint and threshold where applicable, timestamps, state, exact and visual matches, coverage gaps, and interruption detail. For an unstarted scope the timestamp records when the run ended and the record is marked unchecked. The history uses Unix milliseconds.

The scope identifier is SHA-256 over the normalized absolute directory configuration. Windows folds case for ordinary aliases. A scope also carries guarded volume and file IDs and directory birth time when available. The ID does not depend on the order of CLI arguments. Repeated roots reuse Phase 5 deduplication. Overlapping but distinct directories have independent timelines and may legitimately report separate scope events for the same file. A changed path creates a different scope. A replaced object, ambiguous Windows directory identity, or a changed policy breaks comparability. Device and inode identifiers can be recycled, especially where birth time is unavailable.

| Current evidence and preceding comparable evidence | Assessment |
| --- | --- |
| Exact match after a complete verified absence | `CONFIRMED_REAPPEARANCE` |
| First unresolved visual candidate after a complete verified absence | `POSSIBLE_VISUAL_REAPPEARANCE` |
| Exact match with no validated absence baseline or prior exact observation | `FIRST_DISCOVERY` |
| Exact match after an earlier exact observation without a later verified absence | `STILL_PRESENT` |
| Incompatible identity, policy, threshold, algorithm, or time, or no usable comparison | `INSUFFICIENT_EVIDENCE` |

A comparable pair uses the same saved reference ID and digest, scope configuration and identity, and matching policy. Visual policies must also agree on the algorithm version, threshold, and saved perceptual value. A baseline must be a completed `VERIFIED_ABSENT` observation with no coverage gaps, interruption, ambiguity, or unresolved candidates. A later exact finding remains visible even when part of that scan failed. An unknown observation by itself cannot establish absence. Intervening incomplete observations without contradictory identity evidence leave the observation interval open from the start of the last verified absence check through the later completion time. They cannot move its lower bound forward. An incompatible observation for that reference and scope breaks the comparison chain.

The interval contains the relevant observation windows. A live traversal provides no exact arrival time, source, method, or actor. A visual candidate requires human review. Repeated snapshots of an exact copy report `STILL_PRESENT`, and a new complete absence can establish a separate episode. A repeated visual candidate in the same episode produces no additional visual alert.

## Local storage and integrity

The local `.drh` format is a versioned binary snapshot. It uses length-prefixed fields, fixed-width integers, and an OpenSSL SHA-256 checksum over the header and payload. The reader validates record fields, chronological ordering, duplicate IDs, and bounded counts and lengths. The store accepts at most 4,096 observations and 8 MiB, with up to 256 entries per evidence list. Oversized batches fail without evicting older observations. Out-of-order, overlapping, invalid, and clock-rollback timestamps are rejected before commit. Equal millisecond boundaries can be stored, but they cannot establish ordered reappearance evidence.

Readers and writers coordinate on a private sibling lock file. A writer reloads and validates the latest snapshot while holding the lock, builds a complete replacement, flushes it, and publishes it atomically in the same directory. Linux also flushes the directory. A busy lock fails explicitly, and an abandoned temporary file is ignored. A failed validation leaves the prior history untouched. A failure flushing the directory after publication can leave the successor visible with durability unconfirmed. Keep the lock beside the history file while the application is in use.

Path guards reject symbolic links and Windows reparse-point traversal. Linux checks owner-only permissions and single-link status on history and lock files. Windows inherits the destination directory's access controls. Put the history in a folder with private ACLs. Git ignores the history, its lock, and temporary siblings. History contains sensitive paths and fingerprints and no original file contents. The checksum detects accidental corruption and does not authenticate the history. Files remain unencrypted. Use the history only as trustworthy as its storage and provenance.

## DSA and complexity

The Phase 5 scanner still uses the exact HashTable and DoublyLinkedList, directory GeneralTree and DFS, and the visual BKTree. The timeline adds custom HashTables for duplicate observation IDs and for reference-and-scope lookup. Each timeline key's DoublyLinkedList stores ordered observation positions and supports reverse traversal. Verification is synchronous, so Phase 6 adds no automatic job queue or event scheduler.

For `N` observations and `B` serialized bytes, bounded file reads, checksums and snapshot writes take **O(B)** time and space. Hash lookup is expected **O(1)** and worst-case **O(N)**. Appending positions checks for duplicates within a chain of locations. Replay can inspect a reference-and-scope history in reverse for each candidate and takes **O(N²)** worst-case time. The in-memory records, index and assessment list use **O(N + B)** space. File scanning and BK-tree complexities are inherited from the [verification guide](DELETION_VERIFICATION.md).

## Phase 7 integration

`ObservationStore` exposes checked chronological load and transactional batch append. A future SQLite implementation can enforce uniqueness and time ordering within a transaction and use a reference-and-scope index for timeline queries. Preserve recorded evidence and reuse the same comparison rules. Phase 6 stores local snapshots through the file implementation.

## Viva questions

- Why can `UNKNOWN` never establish absence?
- Why do the path and directory identity both matter?
- What keeps two scans of one remaining copy from issuing another reappearance alert?
- What can a checksum detect, and what evidence is needed for authenticity?
- How does atomic replacement protect the preceding snapshot if writing stops?
