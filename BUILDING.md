# Building and releasing mdoor

## Local builds

Use CMake 3.28 or newer with Visual Studio 2022 (Desktop development with
C++) or MinGW-w64. The host is C17. The embedded emulator uses C++.
FetchContent downloads the pinned libdosbox source from Synchronet GitLab,
checks its SHA-256 digest and links it statically. For an offline build,
extract `libdosbox-source.tar.gz` from the release and add
`-DFETCHCONTENT_SOURCE_DIR_LIBDOSBOX=C:/src/libdosbox` when configuring.
Point it at the extracted directory containing libdosbox's `CMakeLists.txt`.

Use separate build directories for the two Windows targets.

```bat
cmake -S . -B build\x64 -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build\x64 --config Release --parallel
ctest --test-dir build\x64 -C Release --output-on-failure

cmake -S . -B build\x86 -G "Visual Studio 17 2022" -A Win32 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build\x86 --config Release --parallel
ctest --test-dir build\x86 -C Release --output-on-failure
```

Look for `Release\mdoor.exe` in the build directory. To stage a release
directory including documentation and credits, run
`cmake --install build\x64 --config Release --component mdoor --prefix build\stage-x64`.

With a single-configuration generator such as Ninja, select the architecture
through the toolchain and set `-DCMAKE_BUILD_TYPE=Release`. The executable
will be in the build directory.

## Tests

The portable tests cover byte framing, split Telnet commands, subnegotiation,
short sends and queue limits. On non-Windows hosts these run without libdosbox.

```sh
cmake -S . -B build/native
cmake --build build/native
ctest --test-dir build/native --output-on-failure
```

The Windows session test starts mdoor with a real inherited loopback socket
and a DOS COM1 echo program. It checks the drive mappings, carrier, every
byte value, backpressure, process exit status, directory exclusion and
return of the same socket with the next menu key still pending. It also
simulates DD returning and removing the drops before IT connects, checks
all byte values over the one-shot listener, and tests busy games, hangups,
unclaimed listener timeout and cleanup. This test substitutes a TCP client
for Mystic. Use the caller tests in README.md to verify a live board.

The 90-byte DOS test fixture is checked in so the session test runs on
builders without NASM. When NASM is on PATH, the build assembles the
source and compares the result byte for byte. After editing the assembly,
regenerate the fixture with `nasm -f bin -o tests/echo.com tests/echo.asm`.

## GitHub releases

The [Windows workflow](.github/workflows/windows.yml) builds and tests x86
and x64 on pull requests and pushes to `main`. Use **Run workflow** on GitHub
to rehearse packaging both architectures and the source archives without
publishing anything.

To publish, tag the tested commit with a new `vMAJOR.MINOR.PATCH` version
and push that tag. For example, for version 1.0.0 run

```sh
git tag -a v1.0.0 -m "mdoor 1.0.0"
git push origin v1.0.0
```

Both builds must pass before the release job runs. It publishes the two
Windows ZIPs, the tagged mdoor source, the exact libdosbox archive verified
by CMake and `SHA256SUMS`. Only the release job has write access. No separate
release token is needed.
