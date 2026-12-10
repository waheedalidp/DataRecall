# DataRecall

**Deleted Doesn't Always Mean Gone.**

DataRecall is a university C++ project for finding retained file copies, verifying deletion across authorized storage, and detecting when a copy reappears. Phase 1 provides the terminal welcome screen and an automated startup test. Phase 2 adds a reusable in-memory library with six manually implemented data structures, tested using synthetic identifiers. Phase 3 adds read-only scanning of an explicitly authorized directory and streaming SHA-256 fingerprints. Phase 4 adds exact copy discovery against a caller-provided inventory and optional visual matching for PNG and JPEG. Phase 5 saves local reference fingerprints and verifies explicitly authorized scopes even after the original is gone. Phase 6 stores local observations and detects comparable reappearances. Phase 7 adds optional SQLite evidence storage.


## Release candidate quick start

Download your platform artifact from the final PR's successful private Actions run. Verify the SHA-256 file against the inner archive, extract the entire archive and run Start-DataRecall with an explicitly selected private demo parent. Open the loopback URL printed in the terminal and enter its separate passcode. The package includes generated image fixtures for the demo. See the [Windows and Linux user guide](docs/final/USER_GUIDE.md).

The [final project report](docs/final/PROJECT_REPORT.md), [demo guide](docs/final/DEMONSTRATION_GUIDE.md), [testing report](docs/final/TESTING_REPORT.md) and [DSA explanation](docs/final/DSA_EXPLANATION.md) accompany the release candidate.

## Prerequisites

- CMake 3.20 or newer, including CTest.
- A C++17 compiler and the matching build tool for your CMake generator. Typical Linux setups use GCC or Clang with Make or Ninja. Windows can use Visual Studio with MSVC and the C++ desktop development workload.

The scanner requires OpenSSL 3 Crypto headers and libraries. On Linux, use the distribution's OpenSSL development package, a Linux 5.6+ kernel, current Linux headers, and a mounted `/proc`. On Windows, use an OpenSSL 3 development build that matches the compiler and target architecture. Set `-DOPENSSL_ROOT_DIR=PATH` at configuration time if needed, and make the matching OpenSSL DLLs available on `PATH` for a dynamic build.

Without supported scanner dependencies, CMake builds the Phase 1 welcome screen and Phase 2 tests. You can explicitly request that baseline with `-DDATARECALL_ENABLE_SCANNER=OFF`. The test suite uses CTest and requires no external test framework.

## Build, test, and run

Run these commands from the project root.

### Linux with Make or Ninja

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/datarecall
```

### Windows PowerShell with Visual Studio

The Visual Studio 2022 generator requires CMake 3.21 or newer.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\datarecall.exe
```

Use the generator for your installed Visual Studio version. With a single-configuration generator such as Ninja on Windows, use the Linux configure, build, and test commands above, then run `.\build\datarecall.exe`.

CTest registers the terminal smoke test and one executable per data structure. To run just the six DSA suites, use `ctest --test-dir build --output-on-failure -R '^datarecall[.]dsa[.]'`. Add `-C Release` for a multi-configuration build.

### Verify the Phase 2 baseline without CMake

On Linux with Bash, GCC, and Python 3, run `./scripts/verify-phase2.sh`. This builds and runs the six DSA suites and the terminal smoke check with strict compiler warnings. It writes build outputs to `build/phase2` by default.

### Phase 3 scanner and Linux fallback

```sh
./scripts/verify-phase3.sh
mkdir -p build/example/nested
printf abc > build/example/example.txt
printf abc > build/example/nested/copy.bin
./build/phase3/datarecall scan build/example
```

The fallback uses Bash, GCC, Python 3, pkg-config, and OpenSSL 3 development files. For a CMake build, substitute `./build/datarecall` or `.\build\Release\datarecall.exe` on Windows. Supply only a directory you authorize. A missing or unreadable path produces an incomplete result, and fingerprints are shown only for successful reads. Keep scan output private.

### Phase 4 copy search

```sh
./build/datarecall find-copies "reference.png" "copies" "archive" --known "copies/registered.png" --threshold 8
```

Supply only authorized paths. Repeat `--known PATH` for more inventory locations. Exact matches and possible visual matches appear in separate lists. Windows MSVC uses WIC from the Windows SDK. On Linux install libpng and libjpeg-turbo development files if authorized to enable image matching. Exact matching remains available in scanner builds without image development dependencies. Run `./scripts/verify-phase4.sh` for the Linux fallback and `./build/phase4/datarecall` for its executable.

Set `-DDATARECALL_REQUIRE_IMAGE_DECODERS=ON` when configuring CMake to require PNG and JPEG support. Both CI platforms require it. The Linux fallback has the equivalent `DATARECALL_REQUIRE_IMAGE_DECODERS=1 ./scripts/verify-phase4.sh` command.

### Phase 5 registration and deletion verification

```sh
./build/datarecall register "approved/original.png" --out "private/reference.drr" --visual
./build/datarecall verify "private/reference.drr" "approved/archive" "approved/second-folder" --policy visual
```

The output record must be a new `.drr` path. Exact-only verification is the default. The visual policy requires usable perceptual evidence and reports unresolved candidates as unknown. The percentage counts distinct registered directory scopes verified absent under the selected policy.

Run `DATARECALL_REQUIRE_IMAGE_DECODERS=1 ./scripts/verify-phase5.sh` for the Linux GCC fallback with image decoding enabled.

### Phase 6 observation history

```sh
./build/datarecall observe private/reference.drr approved/archive --history private/checks.drh
./build/datarecall history private/checks.drh
./build/datarecall events private/checks.drh
```

Supply a private history path and only directories you explicitly authorize. Use `--policy visual` to request perceptual checks. Linux without CMake can run `DATARECALL_REQUIRE_IMAGE_DECODERS=1 ./scripts/verify-phase6.sh` and use `./build/phase6/datarecall`.

### Phase 7 SQLite evidence

Configure with `-DDATARECALL_REQUIRE_DATABASE=ON` to require SQLite 3.37 or later. Create a private directory before running `datarecall db init private/evidence.sqlite3`. Import a saved `.drr` reference and run `db observe` with its ID and explicitly authorized directories. Use `db history` and `db events` to check persisted evidence. See the database guide for recovering a backup and importing legacy history.

On Linux without CMake, run `DATARECALL_REQUIRE_IMAGE_DECODERS=1 ./scripts/verify-phase7.sh`.

### Expected terminal output without arguments

```text
DataRecall
Deleted Doesn't Always Mean Gone.

Welcome to DataRecall.
```

## Documentation

- [Architecture](docs/ARCHITECTURE.md)
- [Data structures guide](docs/DSA_GUIDE.md)
- [Ghost copies and perceptual hashing](docs/GHOST_COPY_DETECTION.md)
- [File scanner and fingerprinting](docs/FILE_SCANNER.md)
- [Saved references and deletion verification](docs/DELETION_VERIFICATION.md)
- [Observation history and resurrection detection](docs/RESURRECTION_DETECTION.md)
- [SQLite evidence storage](docs/DATABASE.md)
- [Requirements](docs/REQUIREMENTS.md)
- [Roadmap](docs/ROADMAP.md)
- [Development rules](AGENTS.md)

## Phase 8 authenticated storage agents

Agents listen on loopback and accept verification only from an enrolled coordinator using mutual TLS. Each scope ID maps to an operator-authorized directory on the agent. Enable the module with `-DDATARECALL_REQUIRE_NETWORKING=ON` and run the synthetic multiprocess demonstration with `ctest --test-dir build -V -R datarecall.network`. The setup guide covers certificates, dependencies, configuration examples and CLI commands. See [Distributed Networking](docs/DISTRIBUTED_NETWORKING.md).

## Phase 9 local dashboard

Build with DATARECALL_REQUIRE_DASHBOARD=ON, adapt the private configuration, and run datarecall dashboard serve --config CONFIG. Open the loopback URL and sign in using the terminal passcode. See the [dashboard guide](docs/DASHBOARD.md).
