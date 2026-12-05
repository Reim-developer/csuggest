# Building csuggest

## Requirements

- C99 compiler (gcc, clang, or MSVC).
- CMake 3.16 or later.
- No library dependencies.
- Tests additionally require a C++17 compiler and network access for the
  GoogleTest download (CMake FetchContent, pinned to v1.14.0).

## Build

```console
$ cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
$ cmake --build build
$ ctest --test-dir build
```

## CMake options

| Option | Default | Meaning |
| --- | --- | --- |
| `CSUGGEST_BUILD_TESTS` | ON | Build the GoogleTest suites and the shell test |
| `CSUGGEST_BUILD_EXAMPLES` | ON | Build `examples/deploy.c` as `deploy` and `examples/todo.c` as `todo` |

## Install

```console
$ cmake --install build
```

Installs the static library and the headers under `include/csuggest.h` and
`include/csuggest/*.h`.

## Consuming with FetchContent

```cmake
include(FetchContent)
FetchContent_Declare(
    csuggest
    GIT_REPOSITORY https://github.com/Reim-developer/csuggest.git
    GIT_TAG v1.1.0
)
FetchContent_MakeAvailable(csuggest)
target_link_libraries(myapp PRIVATE csuggest)
```

## Tests

```console
$ ctest --test-dir build --output-on-failure
```

The suite contains three GoogleTest binaries (parse, completion, config)
and `tests/test_shell.sh`, which runs the generated completion scripts
under real shells: bash is required; zsh, fish, and PowerShell checks run
only when the shell is installed and are otherwise skipped.

## Compilers

The library and the example build with `-Wall -Wextra -Werror` on gcc and
clang, and with `/W4 /WX` on MSVC. The test files are C++17 and build with
the same warning flags.
