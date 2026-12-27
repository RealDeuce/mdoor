# Building and releasing mdoor

## Local builds

Use CMake 3.28 or newer. The host is C17. The emulator uses C++.
The session tests require Python 3.8 or newer. Configure with
`-DBUILD_TESTING=OFF` to build without tests.
FetchContent downloads the pinned libdosbox source from Synchronet GitLab
and checks its SHA-256 digest. For an offline build,
extract `libdosbox-source.tar.gz` from the release and add
`-DFETCHCONTENT_SOURCE_DIR_LIBDOSBOX=C:/src/libdosbox` when configuring.
Point it at the extracted directory containing libdosbox's `CMakeLists.txt`.

### Windows

Use Visual Studio with Desktop development with C++ or MinGW-w64.
Windows links libdosbox statically. Use separate build directories for
the two Windows targets.

```bat
cmake -S . -B build\x64 -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build\x64 --config Release --parallel
ctest --test-dir build\x64 -C Release --output-on-failure

cmake -S . -B build\x86 -A Win32 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build\x86 --config Release --parallel
ctest --test-dir build\x86 -C Release --output-on-failure
```

Look for `Release\mdoor.exe` in the build directory. To stage a release
directory including documentation and credits, run
`cmake --install build\x64 --config Release --component mdoor --prefix build\stage-x64`.

With a single-configuration generator such as Ninja, select the architecture
through the toolchain and set `-DCMAKE_BUILD_TYPE=Release`. The executable
will be in the build directory.

### Linux x86-64

Use GCC or Clang, glibc 2.34 or newer, GNU Make, Autoconf, Automake,
Ninja and Python 3.8 or newer. The installation includes the matching
shared library in `libdosbox/`. Keep that directory with the executable.

```sh
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux --parallel
ctest --test-dir build/linux --output-on-failure
cmake --install build/linux --component mdoor --prefix "$PWD/build/stage-linux"
```

## Tests

The portable tests cover byte framing, split Telnet commands, subnegotiation,
short sends and queue limits. To run only these tests without libdosbox, use

```sh
cmake -S . -B build/native -DMDOOR_TESTS_ONLY=ON
cmake --build build/native
ctest --test-dir build/native --output-on-failure
```

The Windows session test starts mdoor with a real inherited loopback socket
and a DOS COM1 echo program. It checks the drive mappings, carrier, every
byte value, backpressure, process exit status and
return of the same socket with the next menu key still pending. It also
simulates DD returning and removing the drops before IT connects, checks
all byte values over the one-shot listener, and tests hangups,
unclaimed listener timeout and cleanup. This test substitutes a TCP client
for Mystic. Use the caller tests in README.md to verify a live board.

The Linux session test uses the same guest with a real inherited socket
and a shell launching the SSH listener. CI also runs it against the unpacked
Linux tarball to verify the shared library path.

The sharing test starts two DOS guests with a single game directory and
separate Mystic node directories. It checks DOS open modes, shared writes,
and overlapping and adjacent byte-range locks on `GAME.DAT`. While the
first guest holds `TURN.DAT` open in deny-write mode, the second cannot
recreate, truncate, rename or delete it. After normal exit or hangup, the
second guest must be able to lock `GAME.DAT`, rename `TURN.DAT` and delete
the renamed file.

Both DOS fixtures are checked in. When NASM is on PATH, the build
assembles them and compares the results byte for byte. After editing
the assembly, regenerate the corresponding fixture.

```sh
nasm -f bin -o tests/echo.com tests/echo.asm
nasm -f bin -o tests/sharing.com tests/sharing.asm
```

## GitHub releases

The [workflow](.github/workflows/windows.yml) builds and tests Windows x86,
Windows x64 and Linux x64 on pull requests and pushes to `main`. Use **Run
workflow** on GitHub to rehearse packaging all targets and the source
archives without publishing anything.

To publish, tag the tested commit with a new `vMAJOR.MINOR.PATCH` version
and push that tag. For example, for version 1.0.0 run

```sh
git tag -a v1.0.0 -m "mdoor 1.0.0"
git push origin v1.0.0
```

All three builds must pass before the release job runs. It publishes the
two Windows ZIPs, the Linux tarball, the tagged mdoor source, the exact
libdosbox archive verified by CMake and `SHA256SUMS`. Only the release
job has write access. No separate release token is needed.
