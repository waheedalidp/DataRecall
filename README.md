# DataRecall

**Deleted Doesn't Always Mean Gone.**

DataRecall is a university C++ project for finding retained file copies, verifying deletion across authorized storage, and detecting when a copy reappears. Phase 1 provides the terminal welcome screen and an automated startup test. Phase 2 adds a reusable in-memory library with six manually implemented data structures, tested using synthetic identifiers.

## Prerequisites

- CMake 3.20 or newer, including CTest.
- A C++17 compiler and the matching build tool for your CMake generator. Typical Linux setups use GCC or Clang with Make or Ninja. Windows can use Visual Studio with MSVC and the C++ desktop development workload.

The application and DSA library use the C++ standard library. The test suite uses CTest and requires no external test framework.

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

### Expected terminal output

```text
DataRecall
Deleted Doesn't Always Mean Gone.

Welcome to DataRecall.
```

## Documentation

- [Architecture](docs/ARCHITECTURE.md)
- [Data structures guide](docs/DSA_GUIDE.md)
- [Requirements](docs/REQUIREMENTS.md)
- [Roadmap](docs/ROADMAP.md)
- [Development rules](AGENTS.md)
