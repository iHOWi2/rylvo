# Contributing to Rylvo

## Build and test

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
python3 tests/cli.py build/rylvo examples/cove.json                     # no GPU needed
xvfb-run -a python3 tests/cli.py build/rylvo examples/cove.json --gpu   # Linux, Mesa is fine
```

The test suite only uses the Python standard library. Add a test to `tests/cli.py` for every protocol change and every bug fix.

## Sanitizers

```sh
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build-asan -j4
ASAN_OPTIONS=detect_leaks=0 xvfb-run -a python3 tests/cli.py build-asan/rylvo examples/cove.json --gpu
```

## Fuzzing

Two libFuzzer targets cover untrusted input: `fuzz_world` (scene JSON, snapshot round trips, stepping and mesh generation) and `fuzz_model` (glTF/GLB import). They need Clang.

```sh
CC=clang CXX=clang++ cmake -S . -B build-fuzz -DRYLVO_FUZZ=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined,fuzzer-no-link" \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined,fuzzer-no-link" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build-fuzz --target fuzz_world fuzz_model
cp -r fuzz/corpus/model /tmp/corpus && build-fuzz/fuzz_model /tmp/corpus -max_total_time=600
```

Regenerate the seed corpus with `python3 fuzz/make_corpus.py`. When a fuzzer finds a crash, add the input to `fuzz/corpus/` together with the fix.

## Style

Code is formatted with clang-format 18 (`.clang-format`); CI runs `clang-format-18 --dry-run --Werror src/*.cpp src/*.hpp fuzz/*.cpp`. Keep the build warning-free with `-Wall -Wextra -Wpedantic` and `/W4`. Every user-visible error should be a `rylvo::Error` with a documented `code` and a message that starts with the offending field path.

## Changes

Record user-visible changes in `CHANGELOG.md`. Increment the `protocol` number in `src/main.cpp` only for incompatible protocol changes.
