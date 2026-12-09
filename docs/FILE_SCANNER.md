# Phase 3 file scanner

## Entry points and results

`datarecall scan PATH` treats the supplied directory as the caller's authorized scope. The reusable API is `FileScanner::scan(path, cancelCheck)`. For multiple preauthorized requests, enqueue UTF-8 paths in the Phase 2 `Queue` and call `scanNext` to consume one at a time. A single-path CLI invocation calls `scan` directly.

A depth-first stack holds open directory guards and `std::filesystem::directory_iterator` instances. For each observed regular file, the scanner records the name, relative path, byte size, modification time (Unix-epoch seconds and a nanosecond fraction), and scan-time timestamp. It streams file bytes in binary mode, regardless of filename extension. Problems are attached to relative paths. A permission error, link, special entry, interrupted operation, or changed entry makes the scan incomplete. Unseen files below an inaccessible directory cannot be counted. A complete scan means the traversal observed no reported coverage gaps.

The CLI lists successful fingerprints and groups with two or more paths. The unreadable/skipped file count covers observed regular files without a fingerprint. The broader skipped-entry count can also include links and unreadable folders. Exit codes are 0 for complete, 2 for incomplete, 130 for interrupted, and 1 for usage or unrecoverable errors. Ctrl+C requests cancellation between filesystem operations and 64 KiB reads.

## SHA-256 and file stability

The scanner uses the OpenSSL 3 Crypto library. It initializes an EVP SHA-256 context, feeds 64 KiB chunks, and formats the 32-byte result as 64 lowercase hexadecimal characters. It reports a digest only after successful finalization and a stable read. For each hashed file it compares the original handle's identity, size, modification time, and metadata change time before and after reading, checks the byte count, and reopens the name without following links to verify that it still refers to the same observation. Directory metadata is rechecked on exit. These checks can detect changes without offering an atomic filesystem snapshot.

## Traversal boundaries and privacy

On Linux the scanner opens the root component by component with descriptor-relative, no-follow operations. Below that root, `openat2` prevents traversal through symlinks and across mount points, including bind mounts. Entry identities also guard against directory cycles. Iterator and file reads use the pinned descriptors through the system's `/proc/self/fd`. Linux scanner builds require headers with `linux/openat2.h` and a kernel with `openat2` (Linux 5.6 or newer), plus a mounted `/proc`.

On Windows the scanner uses read-only guards on each ancestor and opens reparse points themselves for inspection. It refuses reparse points, including junctions, and uses local drive paths. Windows-only behavior requires a Windows test run. Paths containing a parent traversal component are rejected on both platforms.

Fingerprint comparisons describe bytes observed during the scan. A fingerprint is potentially sensitive because it can identify known content. Keep scan output private. The CLI writes results locally to the terminal. The scanner performs no deletion, upload, database persistence, or deletion verification. Hard-linked paths are reported as separate visible locations and may refer to the same underlying file. Uncooperative or unusual filesystems, state changes outside a file's observation window, and identical-content writes without observable metadata changes can limit detection.

## DSA integration and complexity

- The Phase 2 **Queue** serves authorized requests in FIFO order via `scanNext`.
- The **GeneralTree** records the observed directory hierarchy. Relative paths distinguish directories sharing a name in different branches.
- The scanner's iterative **DFS** uses filesystem iterator frames so each directory can stay open while descendants are scanned.
- The Phase 2 **HashTable** indexes each SHA-256 string. Its **DoublyLinkedList** records that fingerprint's distinct relative locations. Equal fingerprints within this scan are grouped as exact-content candidates.

For `E` observed entries, `D` directories, `H` maximum depth, and `B` bytes read, SHA-256 takes **O(B)** time and **O(1)** extra memory. Iterating takes **O(E)** entry operations plus **O(DH)** worst-case ancestor checks. The current tree's linear identifier checks add **O(D²)** worst-case work. The hash table usually finds a key in constant time, with a collision-chain worst case of **O(F)** for `F` indexed files. Checking for duplicate locations adds up to **O(k²)** across a group of `k` locations. Those bounds omit string lengths and filesystem latency. DFS holds **O(H)** frames and guarded directories. Records, hierarchy, issues, and the index take space proportional to their entries and stored path lengths. The hash buffer stays 64 KiB regardless of file size.

## Build and try it

Use the CMake commands in the README or run `./scripts/verify-phase3.sh` on Linux with Bash, GCC, Python 3, pkg-config, and OpenSSL 3 development files. The script runs the baseline and scanner tests and creates its synthetic fixtures inside the build directory.

```sh
mkdir -p build/example/nested
printf abc > build/example/example.txt
printf abc > build/example/nested/copy.bin
./build/phase3/datarecall scan build/example
```

## Viva questions

- Why is streaming hashing useful for large files?
- How does a symbolic link create a possible traversal loop?
- Why does the scanner compare file identity as well as byte count and modification time?
- Why can two distinct relative paths refer to the same physical file?
- How does the hash table handle a bucket collision, and how does that differ from two equal file fingerprints?
- How does an incomplete result differ from a complete empty directory scan?
