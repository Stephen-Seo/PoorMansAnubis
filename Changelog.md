# Changelog

## Upcoming Changes

## Version 0.8.0

`cxx_impl`: Support conditional compilation for `libcurl` support. By passing
`-DDISABLE_LIBCURL=ON` to `cmake`, `libcurl` support can be disabled. This works
for the regular CMakeLists.txt and the bundled CMakeLists.txt.

 - `cmake -S cxx_impl -B /tmp/build -DDISABLE_LIBCURL=ON`

`rust_impl`: `cargo update`.

## Version 0.7.0

`rust_impl/msql_ffi`: `cargo update`.

`rust_impl`: Support conditional compilation. This allows the `rust_impl` to be
built with only `sqlite` or `mysql` support. By default, both db types are
supported. The options to use only one of either:

 - `cargo build --no-default-features --features sqlite`
 - `cargo build --no-default-features --features msql`

`cxx_impl`: Support conditional compilation. This allows the `cxx_impl` to be
built with only `sqlite` or `mysql` support. By default, both db types are
supported. The CMake options to use only one of either:

 - `cmake -S cxx_impl -B /tmp/build -DDISABLE_MSQL=ON`
    - This disables `mysql` support and keeps `sqlite` support enabled.
 - `cmake -S cxx_impl -B /tmp/build -DDISABLE_SQLITE=ON`
    - This disables `sqlite` support and keeps `mysql` support enabled.

Makefiles in `cxx_impl` directories removed.

Updated GitHub workflow for `cxx_impl` unit tests.

Updated `cxx_impl/build_pma_aarch64.sh` to allow disabling either db types when
compiling.

## Version 0.6.3

`rust_impl`: Minor refactorings related to Error handling.

`cxx_impl`: Change default thread count to 64 (from 16). This should better
handle cases where client connections persist after a request, causing threads
to hang unnecessarily until the connection is timed out.

`cxx_impl`: Refactor timestamp handling for the "allow cache".

`rust_impl`: `cargo update`, update dependencies.

## Version 0.6.2

`rust_impl`: `cargo update`, minor update to Cargo.toml.

`cxx_impl`: Bundled dependency updates:

 - curl 8.23.0 -> 8.24.0
 - sqlite 3.54.1 -> 3.55.0

## Version 0.6.1

`cxx_impl`: Minor refactorings related to "ShutdownHandler".

`cxx_impl`: Update bundled dependencies:

 - xz (lzma) 5.8.4 -> 5.8.5

`rust_impl`: `cargo update`.

## Version 0.6.0

`cxx_impl`: Change default thread count from 4 to 16. Note that by default, the
"thread limit" is used. Thus, when idle, there usually aren't any additional
threads running handling client requests, and this thread count limits the
maximum number of spawned threads to handle client requests.

`cxx_impl`: Add a "ShutdownHandler" to stop persistent connections from not
stopping when the process is closing. Should work with either native sockets or
with libcurl (with or without `--enable-libcurl`).

`cxx_impl` bundled update deps:

 - blake3 1.8.8 -> 1.8.9
 - openssl 4.1.0 -> 4.1.1

`rust_impl`: `cargo update` (this includes updating blake3 to 1.8.9)

## Version 0.5.3

`cxx_impl`: Minor refactorings related to databases; clients in "allow cache"
should not need to query the db.

## Version 0.5.2

`rust_impl`: Fix `--version` on case where `git describe ...` fails.

`cxx_impl`: Fix build failures if project was not cloned from git repository
(CMake files changes, minor source changes).

`rust_impl`: `cargo update`.

## Version 0.5.1

Remove indexes from databases on timestamp-related columns as it was determined
that they were not needed.

`cxx_impl`: Minor refactorings related to periodic db cleanup function.

`rust_impl`: Fix `--version`, `cargo update`.

## Version 0.5.0

`rust_impl` and `cxx_impl`: Refactor how the allowed-cache is handled. Add args
to set the allow-cache-entry-expire-time and to set the interval at which the
allowed-cache is cleared.

`cxx_impl`: Update bundled dependencies:

 - blake3 1.8.7 -> 1.8.8

## Version 0.4.0

`rust_impl` and `cxx_impl`: Refactor how databases were used, should result in
faster accesses.

`cxx_impl`: Error on start if sqlite failed to init.

`cxx_impl`: Add flag `--interactive-challenge-timeout=<minutes>`. This flag
existed in the Rust version, but in the C++ version an alternate flag
`--interactive-challenge-timeout-mins=<minutes>` existed.

Update README.txt to have latest "help text" from Rust and C++ versions.

Update README.txt to note the usage of the SIGUSR1 signal.

`cxx_impl`: Update bundled dependencies:

 - zstd 1.5.7 -> 1.6.0

`rust_impl`: `cargo update`

`rust_impl` and `cxx_impl`: Impl `--periodic-cleanup-interval=<min>` that sets
the interval that the db is cleanup (default 2 minutes).

## Version 0.3.2

Minor tweak to GitHub actions workflow for unit tests.

rust\_impl: Cargo.toml:

 - `salvo` 1.0 -> 1.2
 - `rusqlite` 0.41 -> 0.43

Also `cargo update` in rust\_impl.

## Version 0.3.1

Update `cxx_impl/build_pma_aarch64.sh`.

Make `--force-i-bezier` and `--force-i-sq-sine` mutually exclusive.

## Version 0.3.0

Update challenge\_impl to enable forcing only bezier or sq/sine interpolation
when generating interactive challenges.

Update cxx\_impl and rust\_impl to add `--force-i-bezier` and
`--force-i-sq-sine` flags and expected behavior when generating interactive
challenges.

## Version 0.2.5

cxx\_impl: Minor tweak to CMakeLists.txt:

 - Display message of flag to enable if additional-compile-flags are
   unset/disabled.

rust\_impl: Internal refactorings related to access cache.

cxx\_impl: Internal refactorings related to access cache.

## Version 0.2.4

Refactor `libdb_msql_capi.a` compilation.

cxx\_impl CMakeLists.txt:

 - opt-in to flags that Debian Trixie's gcc doesn't support.
 - Minor fix to git-version related messages in CMakeLists.txt .

## Version 0.2.3

cxx bundled: Update bundled dependencies:

 - lz4 1.11.0 -> 1.11.1

## Version 0.2.2

cxx\_impl: Fix endpoint urls not resolving correctly due to inconsistent
handling of urls.

rust\_impl: `cargo update`, clippy fixes

## Version 0.2.1

cxx\_impl: Minor refactorings of CMakeLists.txt .

Fix `cxx_impl/Makefile` to build `libdb_msql_capi.a` properly.

Refactor `cxx_impl/bundled/CMakeLists.txt` and `cxx_impl/bundled/Makefile` to
use variables for bundled dependencies' versions.

Update cxx bundled dependencies:

 - lz4 1.10.0 -> 1.11.0
 - zlib 1.3.2 -> 1.4

rust\_impl: `cargo update`

## Version 0.2.0

Fix rust\_impl rebuild failing due to build-script.

Use "git describe --tags --long" for additional version info when using the
`--version` flag.

For both rust\_impl and cxx\_impl:  
Rebuild sources that display "git-version" when using `--version` flag.

Update bundled dependency:

 - nghttp2 1.70.0 -> 1.71.0

rust\_impl: `cargo update`, and update dep `rusqlite`.

## Version 0.1.0

First versioned PoorMansAnubs with features:

 - Protects a destination url with 2 possible challenge-verification types
    - Verify via "factors" that is done automatically in the browser with JS
       - This method generates a large number and the client's answer must be all the factors of the large number
    - Verify via generated image and manual input with matching word (captcha)
       - This verification method defaults to JS/JSON submission, but can be changed to use a REST API by using the `--enable-rest-api` option
 - Implemented in both C++ and Rust
    - Rust version uses reqwest to forward requests, and salvo to handle requests
    - C++ version uses unix sockets for most requests, and libcurl (when enabled with `--enable-libcurl`) to forward requests to https destinations
 - Uses either Sqlite or MySQL to persist data (temporarily) to keep track of allowed clients, timed-out clients, and data related to challenges presented to the client

Check the `-h` or `--help` options for either Rust or C++ versions for more info.
