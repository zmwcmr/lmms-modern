# sfizz (vendored)

This directory contains the [sfizz](https://github.com/sfztools/sfizz) SFZ engine,
vendored into LMMS for the `SFZ Player` instrument plugin (`plugins/SfizzPlayer`).

It is built as a static library (`sfizz::static`) and linked into the plugin, so
LMMS does not depend on a system-wide libsfizz installation.

## Origin

| | |
|---|---|
| Upstream project | https://github.com/sfztools/sfizz |
| Version | 1.2.3 |
| Tag | `1.2.3` |
| Commit | `4e70dc0bef53b41f2853ed46e26f5911114c92d0` |
| License | BSD-2-Clause (see `LICENSE`); third-party components keep their own licenses |

The copy is the library tree of the tag, with all git submodules vendored in
place (`external/abseil-cpp`, `external/simde`, `external/filesystem`,
`external/st_audiofile` and its `thirdparty/` audio decoders, plus the small
header-only helpers).

`benchmarks/` was removed because it only carries ~12 MB of benchmark audio and
is disabled at configure time. Everything else, including `tests/`, is kept so
that local changes to the engine can be checked against the upstream test suite
in a standalone build. The LMMS build forces SFIZZ_TESTS off to keep the
engine suite separate from LMMS tests.

```sh
cmake -S src/3rdparty/sfizz -B build-sfizz -DSFIZZ_TESTS=ON -DSFIZZ_JACK=OFF \
  -DSFIZZ_RENDER=OFF -DSFIZZ_DEMOS=OFF -DSFIZZ_BENCHMARKS=OFF \
  -DSFIZZ_GIT_SUBMODULE_CHECK=OFF -DENABLE_LTO=OFF
cmake --build build-sfizz --target sfizz_tests
ctest --test-dir build-sfizz --output-on-failure
```

## LMMS patches

Keep this list up to date; it is what makes an upstream update a reviewable diff.

1. `cmake/SfizzConfig.cmake` — do not write `CMAKE_CXX_STANDARD` into the global
   cache. LMMS builds with C++20, while sfizz 1.2.3 fails to compile as C++20
   (it still relies on `char8_t`-incompatible `u8string` handling). The subtree
   now defaults to C++17 through the `SFIZZ_CXX_STANDARD` variable, which
   overrides the parent's standard only for this directory tree.
2. `cmake/SfizzConfig.cmake` — keep the library output inside the LMMS build
   tree (`${CMAKE_BINARY_DIR}/3rdparty/sfizz/...` instead of `library/...`).
3. `CMakeLists.txt` — define `BUILD_TESTING` as a normal variable instead of a
   cache entry. As a cache entry it leaked into LMMS' configuration and
   switched off CTest for the whole project.
4. `src/sfizz/FilePool.cpp` — when a `sample=` path escapes the root directory
   and does not exist there, retry it without the leading `..` components.
   Sforzando libraries disagree about the reference point: SM Drums writes
   `..\Samples\...` inside `mappings/`, Karoryfer's guitars write
   `../Samples/...` inside `Programs/modules/...`. Both end up one level below
   the library root, so the fallback makes both resolve without changing how
   the exact paths are treated.

## Updating

```sh
git clone https://github.com/sfztools/sfizz.git /tmp/sfizz
git -C /tmp/sfizz checkout <tag>
git -C /tmp/sfizz submodule update --init --recursive
rsync -a --exclude 'benchmarks/' --exclude '.git*' /tmp/sfizz/ src/3rdparty/sfizz/
# then re-apply the patches above and update this file
```
