# Phase 4 ghost copy detection

A ghost copy is a matching location absent from the caller's known-location inventory. A byte-identical file already registered in that inventory is a known copy. An empty inventory makes all other exact matching locations newly discovered. The report describes a search within the supplied directories at scan time.

| Result | Meaning |
| --- | --- |
| `EXACT_MATCH` | Accessible, stable observations have matching SHA-256 fingerprints. The report identifies the location as known or newly discovered. |
| `POSSIBLE_VISUAL_MATCH` | Two usable image fingerprints are within the requested Hamming distance. The number counts differing bits. |
| `NO_MATCH_OBSERVED` | The successfully checked scope yielded no exact or enabled visual match. |
| `UNKNOWN` | The scope has an evidence gap, such as a missing directory, a skipped link, or an undecodable candidate for a usable image reference. |

A single scope can report positive matches and `UNKNOWN` coverage. Each root retains its own observations. The consolidated search result and terminal output show one match per location across overlapping roots. If a live location produces both visual and exact observations, the consolidated result shows the exact match. Cancellation preserves completed observations and marks unchecked roots as `UNKNOWN`.

Reference exclusion, inventory checks and consolidation all use normalized absolute paths. Ordinary Windows paths use ordinal case-insensitive comparison so changing the case of a drive or component does not create another location. Linux comparison is case-sensitive. The Windows alias policy can conflate case-distinct names in opt-in case-sensitive directories. Hard links and aliases such as alternate Windows short names may still appear as distinct locations.

## How matching works

1. The Phase 3 scanner opens the explicitly supplied reference as a regular file using the same platform guards it uses for child entries. It streams SHA-256 while optionally retaining bounded image bytes from that same stream. A second metadata check validates the file and its current name before any bytes reach a decoder.
2. Each authorized directory is traversed with the Phase 3 scanner. Its custom HashTable and DoublyLinkedList identify exact locations from the reference digest. With a usable visual reference, the search also fingerprints unequal image candidates and indexes them in a custom BK-tree.
3. The engine queries the BK-tree and classifies the results. Only exact matches are described as known or newly discovered matching copies. A visual match is a candidate for human review.

Ordinary non-image references run exact searches. By file signature or recognized extension, image references request visual matching as well. An unsupported, damaged, low-detail, or oversized image reference keeps exact matching available and records a visual evidence gap. The same principle applies to an unprocessable non-exact image candidate when the reference has a visual fingerprint.

## 64-bit perceptual fingerprint

The decoder accepts PNG or 8-bit JPEG. Windows builds using MSVC use Windows Imaging Component (WIC), an operating-system component. Linux and other supported toolchains can use libpng and libjpeg-turbo development packages. libpng uses the permissive libpng license. libjpeg-turbo uses the IJG, modified BSD, and zlib licenses. OpenCV development files were unavailable in the development workspace. With no decoder backend, exact matching and the previous scanner remain available.

WIC and libpng/libjpeg-turbo are separate implementations. The same preprocessing, DCT and threshold run on both platforms. Decoder-specific rounding and color conversion can still affect coefficients near the median, especially for JPEG, so the public comparison reports a Hamming distance and a decision within the requested threshold.

The shared synthetic fixtures measured the same distances on Linux with libpng/libjpeg-turbo and Windows with WIC. At the default threshold of 8, the resized PNG matched at 0, the recompressed JPEG matched at 1, and the unrelated PNG was outside the threshold at 31. On each backend, adding the EXIF orientation tag left the JPEG fingerprint unchanged. These measurements describe the fixtures.

The code caps encoded inputs at 8 MiB, each dimension at 4,096 pixels, and decoded area at 4,194,304 pixels. It checks the header before decoding, bounds PNG chunks and checks their CRCs, and omits ancillary PNG metadata other than transparency. The supported decoder produces RGBA, which the application converts to a fixed grayscale weighting and composites over white. It works in stored pixel orientation for both formats, ignoring EXIF rotation tags.

The grayscale image is box-resampled to 32 by 32. A nearly flat thumbnail with intensity range below four gray levels is skipped. A two-dimensional DCT then yields frequency coefficients. The code visits the first 64 non-DC coefficients in increasing diagonal order, compares them against their median, and packs the comparisons into a 64-bit integer. A small comparison tolerance reduces numerical noise on coefficients that lie near the median. Hamming distance XORs two hashes and counts the set bits. Its range is 0 to 64.

The initial threshold is 8. Resize and JPEG recompression can leave fingerprints close. Other transformations, cropping, rotation, contrast changes, and unrelated similar layouts can cause missed or false matches. The observed distance is a count rather than a probability. This phase performs no deletion or erasure assessment.

## BK-tree and complexity

Each BK-tree node owns one fingerprint and a list of distinct locations with that fingerprint. Outgoing edges are labeled by the Hamming distance to the child. At a node with query distance `d`, the triangle inequality lets the search skip edges outside `[d - radius, d + radius]`. The implemented stack traversal is iterative, and results sort by distance, location, then fingerprint. The flat node ownership makes cleanup iterative as well.

For `n` distinct keys and `L` stored locations, storage is **O(n + L)** plus the location strings. Inserting follows a single tree path and can take **O(n)** in a degenerate tree, plus a linear same-fingerprint location check. Hamming distance runs in bounded time for 64 bits. Searching visits `v` nodes and sorts `m` matching locations, taking **O(v + m log m)**. Sparse edge scans have at most 64 positive-distance edges per node. In the worst case, **v = n**, so search can inspect the entire index. Traversal and results use **O(n + m)** auxiliary space in the worst case.

Exact hashing takes linear time in bytes read. Visual work per selected image includes linear input validation and decoded pixel conversion, supported decoder work, and a fixed-size DCT. Guarded byte capture retains one selected image at a time, plus bounded decoder and normalization buffers. No image content is written out by the search.

### Measured benchmark

A Linux GCC `-O3` run used 15,000 generated 64-bit values, a fixed seed, and 500 queries per radius. Each query flipped one bit of an existing value. Both paths constructed and sorted full match lists, and the benchmark compared their result counts for every query. Independent tests compare full results against brute force. Index construction took 3.732 ms. These timings describe this dataset and machine.

| Radius | BK search (ms) | Linear search (ms) | Total matches |
| --- | ---: | ---: | ---: |
| 1 | 0.979 | 302.723 | 500 |
| 8 | 311.256 | 297.271 | 500 |
| 16 | 473.926 | 299.099 | 772 |
| 24 | 519.999 | 314.529 | 225156 |

In this run pruning paid off at radius 1. Wider radii visited more of the tree and favored linear search.

## Run a private local search

From the project directory, build with CMake and use an authorized reference and directories. Repeat `--known PATH` for each inventory location. Relative arguments resolve from the current working directory. Use `--` before any further directory names that begin with a dash.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDATARECALL_REQUIRE_IMAGE_DECODERS=ON
cmake --build build
ctest --test-dir build --output-on-failure
./build/datarecall find-copies "reference.png" "copies" "archive" --known "copies/existing.png" --threshold 8
./build/benchmark_bk_tree
```

On Debian the development packages are `libpng-dev` and `libjpeg62-turbo-dev`. The Ubuntu CI uses `libpng-dev` and `libjpeg-turbo8-dev`. Omit `-DDATARECALL_REQUIRE_IMAGE_DECODERS=ON` to allow an exact-only build when decoder dependencies are absent. With the option enabled, CMake fails explicitly if the scanner or a decoder backend is missing, and the visual test executables fail if their backend is disabled.

On Linux with GCC but without CMake, use `DATARECALL_REQUIRE_IMAGE_DECODERS=1 ./scripts/verify-phase4.sh` and run `./build/phase4/datarecall`. On Windows with Visual Studio, build with `--config Release`, use `-C Release` with CTest, and run `.\build\Release\datarecall.exe find-copies ...`. Exit codes are 0 for complete, 2 for incomplete, 130 for interrupted, and 1 for a usage or unrecoverable error.

Use synthetic images for development. The committed test images are generated by `tests/ghost/generate_fixtures.py`. Pillow is only needed to regenerate those fixtures. Images and results are processed locally. Keep fingerprints and paths private. The platform guards refuse linked paths, including Windows directory junctions, and retain the Phase 3 stability checks. These are live observations, with no atomic snapshot of a changing filesystem. Cancellation is cooperative between filesystem reads and candidate processing.

## Proposed saved-fingerprint input for Phase 5

Give a future verification request an explicit choice of reference source, such as `std::variant<AuthorizedReferenceFile, SavedFingerprints>`. The saved record should carry a validated 64-character hexadecimal SHA-256 digest, the capture timestamp and provenance, and an optional 64-bit perceptual fingerprint with an algorithm/version tag.

The saved reference mode should accept the record without opening the original file. Require the same explicit authorized roots and known-location inventory as a live search. An optional original path is provenance. If a matching file has reappeared there and the caller authorized that location, include it in the findings. Validate the SHA-256 digest before starting the scan, and only compare perceptual values produced by a supported algorithm version. If relevant visual or scan evidence is unavailable, report an evidence gap while retaining exact findings. A missing original is not by itself evidence of deletion across storage. This is an interface proposal for Phase 5.

## Viva questions

- What evidence distinguishes a known exact copy from a newly discovered one?
- Why do SHA-256 and a perceptual hash answer different questions?
- Why does the BK-tree prune using the triangle inequality?
- Why can a wider threshold make a BK-tree slower than a linear search?
- Why are low-detail and out-of-scope images reported as gaps?
- How can a search expose a positive match even when another location is inaccessible?
