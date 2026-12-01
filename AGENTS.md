# cppreference-mcp

## Working agreement

- **An identified issue is reported and fixed, not just reported.** A finding
  in a build, a test, a lint run, a live probe or a review is an item of work.
  Report it with the evidence that produced it, then fix it in the same pass, or
  state the one reason it is out of scope and who it belongs to. Listing a
  defect and moving on is not a finished task.
- **Never stop silently.** When something needs a decision the author has not
  given — committing, pushing, deleting, rewriting a document, changing an
  upstream dependency — ask, and say what the options are. Do not leave work
  half-applied and end the turn without saying so, and do not idle waiting for a
  prompt that names the next step: state what is next and continue, or ask the
  one question that unblocks.
- **Prose is written, not scripted.** A reflow script damaged this file once by
  rewrapping paragraphs nobody asked it to touch. Line breaks in Markdown are
  written by hand and checked with `markdownlint`; a tool may validate, not
  rewrite.
- **Two documents, two audiences.** `README.md` is what an operator reads: the
  tool and its argument, the build and run commands, the configuration keys with
  their defaults and bounds, the protocol and transport rules, what the converter
  repairs, how to point a client at the port. This file is what a maintainer
  reads: the module rules, the threading and lifetime decisions, the traps
  measured the hard way, the gates. A change to a default, a key, a tool name or
  schema, a protocol revision, a transport status or a build command belongs in
  both: the README states the behaviour a user depends on, this file states the
  reason it is that way. Edit one and the other goes stale, and the stale one is
  what a newcomer follows.

## Build

```bash
cmake -S . -B cmake-build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build cmake-build-debug
```

Release: replace `cmake-build-debug` with `cmake-build-release`.

`-G Ninja` is not a preference. With no cache to read, CMake takes its default
generator — Unix Makefiles on macOS — and Makefiles cannot build named modules:
the `configuration` dependency dies at `CMakeFiles/configuration.dir/all`. A
directory configured one way cannot be switched in place, so delete it and
configure again rather than re-running with a different `-G`. This was measured
the hard way: the recipe above without `-G Ninja`, on a directory whose cache
had been wiped, produced two build failures and a test suite that did not exist.

Run: `out/Debug/cppreference-mcp` (binary + `config.json` copied alongside).

The build needs upstream LLVM, not Apple clang: the `configuration` dependency is
built on named modules and a consumer must compile them with the same toolchain
that produced them. `CMakeLists.txt` selects `/opt/homebrew/opt/llvm` before
`project()` when the compiler it would otherwise use is an Apple one, and prints
which compiler it chose. `brew install llvm` provides it. A build directory
already configured with Apple clang cannot be switched in place — delete the
directory and configure again; the configure step says so rather than letting a
module syntax error surface later. Pass `-DCPPREFERENCE_PREFER_LLVM=OFF` to opt
out of the selection.

`libconfiguration.2.dylib` is built into the same `out/<config>/` directory as the
binary, and the binary finds it through its build-tree rpath.

Two build directories, no more: `cmake-build-debug` and `cmake-build-release`. The
opt-in extras (`-DBUILD_TESTS=ON`, `-DENABLE_COVERAGE=ON`, `-DENABLE_SANITIZERS=ON`,
`-DENABLE_FUZZING=ON`) are switches on the Debug directory, not separate
directories of their own.

`out/<Debug|Release>` is shared by every build directory of that type, so it is
not cleared when a build directory is deleted or reconfigured with a different
dependency version. When the configuration dependency moves, delete
`out/<type>` alongside the build directory: a binary left behind from the old tree
loads the new dylib and dies at start-up on a missing module symbol.

A reconfigure racing a build is the one failure here that is not imaginary.
CLion reloads the CMake project whenever `CMakeLists.txt` changes, and its own
`cmake` re-runs FetchContent's git step against the same `_deps` checkouts —
`ps` caught it mid-flight, 24 seconds into a run of its own. The interleaving
leaves a dependency half cloned, and the symptom is a `clang-scan-deps` failure
on a header that is plainly present (`'nlohmann/json.hpp' file not found`,
`'httplib.h' file not found`), once bad enough to break the checkout's git
metadata. Check with
`git -C cmake-build-debug/_deps/nlohmann_json-src rev-parse HEAD`, rebuild once
to let it settle, and stop the IDE reloading this directory — turn its automatic
reload off, or point its profile at a throwaway directory while a gate runs —
before reading the failure as a defect in the source. Confirmed 2026-11-30.

A **wiped cache** reads the same way but is the opposite problem. CLion's *Reset
Cache and Reload Project* deletes `CMakeCache.txt` and `CMakeFiles/`, which takes
every `.pcm` with it; a language server holding no module files then reports the
module names in the source as unresolvable. That report is the IDE's, not the
compiler's: clang has no `module 'X' is ambiguous` diagnostic at all — the
closest strings in its table are `failed to find module file for module 'X'` and
`file 'X' has been modified since the module file was built`. So check the tree
before believing anything about the source:

```bash
find cmake-build-debug -name '*.pcm' | head     # empty means the tree is gone
```

If it is empty, delete both build directories *and* `out/<type>` — otherwise the
stale binary in `out/` answers tests that the new tree never built — and
configure again with `-G Ninja`. Confirm the same line still compiles under the
compiler before touching it:

```bash
/opt/homebrew/opt/llvm/bin/clang++ -std=c++23 -fsyntax-only \
  @cmake-build-debug/CMakeFiles/<target>.dir/<path>.o.modmap <file>
```

## Tests

```bash
cmake -S . -B cmake-build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON
cmake --build cmake-build-debug
ctest --test-dir cmake-build-debug --output-on-failure
```

**Read the build before the tests.** A failed build leaves `ctest` with nothing
real to run, and it fails in a way that is easy to misread as a result. When
`out/<type>` no longer holds the binary, `gtest_discover_tests` registers the
placeholder `cppreference-mcp-tests_NOT_BUILT` and the run says
`1 tests failed` for a test that was never compiled — the fix is in the build,
not the suite. When a *stale* binary is still there, the opposite and worse
thing happens: the old suite passes and the gate looks green while nothing was
rebuilt. `ctest` says nothing about either case, so gate on the build:

```bash
cmake --build cmake-build-debug || exit 1
ctest --test-dir cmake-build-debug --output-on-failure
```

`ctest` also exits **0** when there are no tests to register at all: an IDE
reconfigure that resets the cache flips `BUILD_TESTS` back to `OFF`, the suite
stops being registered, and the command prints `No tests were found!!!` while
reporting success. A chained gate therefore goes green with the entire suite
missing — which happened during this work and was caught only because the test
count was being read. Check the count line, or guard it:

```bash
ctest --test-dir cmake-build-debug --show-only | grep -q 'Test #' || exit 1
ctest --test-dir cmake-build-debug --output-on-failure
```

Suites: `ParserTest` (markdown conversion), `ProtocolTest` + `EraTest` +
`HttpStatus` + `VersionLists` (MCP protocol), `HttpPolicy`/`HttpTransport`
(transport admission and status wiring), `Cache`/`SqliteDb` (storage
round-trips), `FileDumpTest` (the dump directory's reset and write),
`RetryBudget` (retry deadlines), `ConfigTest`/`ConfigTypes`
(validation), `IntegrationTest` (the whole server over a socket), and
`module_firewall` (a separate target, not gtest: it imports every
module with no include directories and uses them, so a third-party type in an
interface fails the build), and `fuzz_html_to_markdown` (also not gtest, and only
when `-DENABLE_FUZZING=ON`: 30 seconds of libFuzzer against the converter, which
is a smoke check rather than a hunt — see *Fuzzing the parser*). Test files import
the modules they name instead of including their headers, and link the layer
libraries rather than recompiling their sources.

`IntegrationTest` (`tests/integration_tests.cpp`) starts the real `Server` on a
loopback port the kernel assigned and drives it with JSON-RPC over a socket,
against a mock cppreference.com in the same process: `client.base_url` points at
it, `cache.path` at a temporary directory. Both eras, the admission rules
(including the two a well-behaved client cannot get wrong, which are written to
the socket as bytes), the tool handler, the parser, the SQLite cache and the
retry loop all run together, on the path a client actually takes. Nothing leaves
the process, so the suite needs no network — and the mock's request counters are
what prove a second lookup was a cache hit, and that a search which found
nothing fetched no page behind it.

```bash
./out/Debug/cppreference-mcp-tests --gtest_filter='IntegrationTest.*'
```

The same rule covers the IDE tools: run the Homebrew pair,
`/opt/homebrew/opt/llvm/bin/clang-tidy` and `.../clangd`. A bundled clangd
substitutes its own `-resource-dir` for the compiler named in the compile
database, so the builtin headers of that compiler go missing — `'stdarg.h' file
not found`, `unknown type name '__uint32_t'` — and every file fails to parse,
the module importers first among them.

Matching the *pair* is not enough; it has to be the same **major version** as the
compiler that wrote the `.pcm` files. Measured 2026-11-30 on
`src/config/config_impl.cpp`, same compilation database, four runs:

| language server | one build tree | both build trees merged |
| --- | --- | --- |
| clangd 23 (Homebrew, matches the compiler) | 0 errors | 0 errors |
| clangd 24 (CLion's bundled fork) | 16 errors | 16 errors |

CLion's clangd logs `Failed to auto-detect resource directory` and asks for
`…/Cellar/llvm/23.1.6/lib/clang/24`, a directory that does not exist — only
`lib/clang/23` does. Its module BMIs are unreadable for the same reason, which is
what surfaces as a red `import configuration;` in the editor. Feeding it both
targets' entries changes nothing, so the fix is the version, not the project
model: point the IDE at the Homebrew clangd (`clangd.executable.path` under
Help → Edit Custom Properties) or move the toolchain and both build trees to the
same release as the IDE's clangd, and reconfigure from scratch either way.

Coverage (Clang). Every project target is instrumented, not just the test
binary: the code the suite exercises lives in the module libraries, and
instrumenting only the test target reports them as never executed. Every
executable that links an instrumented archive also gets the flag on its link
line, because clang emits an undefined `__llvm_profile_runtime` into each
instrumented object and only the driver pulls the runtime in — a plain
`cmake --build` must link, not just `--target cppreference-mcp-tests`.
`-DENABLE_COVERAGE=ON` without `-DBUILD_TESTS=ON` now warns rather than
silently doing nothing, since the profile is collected by the test binary.

```bash
cmake -S . -B cmake-build-debug -G Ninja -DBUILD_TESTS=ON -DENABLE_COVERAGE=ON
cmake --build cmake-build-debug --target cppreference-mcp-tests
cd out/Debug
LLVM_PROFILE_FILE=cppreference.profraw ./cppreference-mcp-tests
/opt/homebrew/opt/llvm/bin/llvm-profdata merge -sparse cppreference.profraw \
    -o cppreference.profdata
/opt/homebrew/opt/llvm/bin/llvm-cov report ./cppreference-mcp-tests \
    -instr-profile=cppreference.profdata \
    ../../src/server/protocol.cpp ../../src/db/db_impl.cpp
```

The two LLVM tools are the Homebrew ones, not `xcrun`. The profile comes from
the Homebrew clang that builds this project, and Apple's `llvm-profdata` is
older than that format: it stops with `raw profile version mismatch: Profile
uses raw profile format version = 11; expected version = 10` and no report is
produced. Verified 2026-11-29 against the current toolchain.

Sanitizers. `-DENABLE_SANITIZERS=ON` builds with ASan and UBSan, but on this
platform LeakSanitizer is **off by default**, so a leak-free run needs it
asked for:

```bash
ASAN_OPTIONS=detect_leaks=1 ctest --test-dir cmake-build-debug
```

Without that variable a 64-byte `new int[64]` left reachable exits 0 under
`-fsanitize=address` — checked, not assumed — so the leak claim in *Handle
lifecycle* below only holds when LSan is explicitly enabled.

### Fuzzing the parser

`tests/fuzz_html_to_markdown.cpp` is a libFuzzer entry point for
`convert_html_to_markdown()`. That function is the natural target: `std::string`
in, `std::string` out, no network, no filesystem, no clock, and every page the
server serves goes through it.

```bash
cmake -S . -B cmake-build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug -DENABLE_FUZZING=ON
cmake --build cmake-build-debug
ctest --test-dir cmake-build-debug -R fuzz_html_to_markdown --output-on-failure
```

`-DENABLE_FUZZING=ON` is Debug-only and Clang-only, and the configure step says
so rather than building something that cannot find bugs. It puts
`-fsanitize=fuzzer-no-link,address,undefined` on every target and links the fuzz
executable with `-fsanitize=fuzzer`. The `no-link` half is what keeps the server,
the test binary and the firewall building in the same configuration: the coverage
counters resolve against the runtime without pulling in libFuzzer's `main`.

What a run looks for:

- a crash, a leak at exit, or UB anywhere in the converter, including inside html_md
  and gumbo. Those are instrumented too, because a parser defect is usually a
  dependency defect, and instrumenting only the call site leaves the search over
  the passes blind.
- a hang: one input over `-timeout`. That is how a quadratic pass across a
  pathological row surfaces; no hand-written test picks that row.
- a non-deterministic conversion. The target converts every input twice and compares.
  MemorySanitizer, the tool that would normally catch a read of uninitialized memory,
  does not run on this platform, and a scratch buffer left set between calls is
  exactly what the documented statelessness of the converter rules out.

`fuzz/seeds/` holds six small hand-written pages naming the constructs the passes
act on: a `<tbody>` table with no `<thead>`, an unterminated `pre`, the div-built
description list, MediaWiki anchors, the escaped LaTeX fragment. They are seeds,
not the corpus. The corpus is the `.html` dumps in `out/Debug/files/`, which a
fresh clone does not have — so the ctest case carries the seeds alone, and a hunt
passes more. `fuzz/dictionary.txt` gives the mutator the markup vocabulary, so it
stops rediscovering that `<` begins a tag.

**Argument order matters, and getting it wrong is expensive.** libFuzzer writes
every new unit into the *first* corpus directory it is handed (measured 2026-12-01:
given two directories, the first grew from 6 files to 442 while the second did not
change). So the first argument is always a scratch directory, and the seeds and
page dumps follow it as read-only inputs. The first version of this passed
`fuzz/seeds` first: one ten-minute hunt left 1 308 mutated files and 68 MB in the
source tree, visible only as a `fuzz/` line in `git status`. `fuzz/work/` is the
scratch directory and is gitignored; the build directory has its own
(`cmake-build-debug/fuzz-corpus`), which is what the ctest case uses.

A hunt, by hand, with a budget in minutes and the real pages alongside the seeds:

```bash
mkdir -p fuzz/work
ASAN_OPTIONS=detect_leaks=1 \
LSAN_OPTIONS=suppressions=fuzz/leak-suppressions.txt \
./out/Debug/cppreference-mcp-fuzz fuzz/work fuzz/seeds out/Debug/files \
    -dict=fuzz/dictionary.txt \
    -artifact_prefix=cmake-build-debug/fuzz-artifacts/ \
    -timeout=20 -max_total_time=600 -error_exitcode=1
```

The ctest case runs the same binary for 30 seconds: enough to show the target builds,
the corpus loads and the instrumentation is live. It is a smoke check, not a hunt.

Measured baseline, 2026-12-01, this machine and toolchain (Homebrew LLVM 23.1.6,
arm64, `-O1 -g` with the sanitizers): 600 seconds over `fuzz/seeds` plus two real
page dumps gave 20 305 runs, 7 638 coverage PCs, and no artifact — no crash, no
UB, no leak, no hang, no non-determinism. Throughput was about 34 runs per second,
which is low: the seeds include a 170 KB page and the target converts every input
twice. A hunt that starts from that baseline is measuring whether *new* code paths
appear, so compare the PC count rather than the run count.

Turning the switch back off leaves `out/Debug/cppreference-mcp-fuzz` behind: `out/`
is shared by every build directory of that type and CMake does not clean it. The
stale binary is not wired into ctest in the shipping configuration, but it is the
same trap *Build* describes for the rest of `out/<type>`, so delete it.

`fuzz/leak-suppressions.txt` hides one leak that belongs to libFuzzer rather than
to this code: the RSS watchdog thread is never joined, so 56 bytes are reachable
at exit in every run. Measured 2026-12-01: without the suppression the target
exits 1 on a clean corpus; with it, 45 seconds of fuzzing exits 0 and LSan prints
the suppression as used, which is how the run shows the leak check is live rather
than switched off.

Triage: the artifact file *is* the reproducer (`cppreference-mcp-fuzz <that-file>`),
already minimised by the driver. Reproduce it, turn it into a `ParserTest` case
with the output now expected, then decide whether the repair belongs in a pass
here or upstream in html_md, where the two known defects already live.

The honest limit: this is not a security boundary. Input comes from
`en.cppreference.com` over HTTPS, and a failed conversion costs one lookup. What
fuzzing buys is reach: hand-written documentation HTML at scale takes shapes the
fetched pages never showed, and the sanitizers are what stands between one of those
shapes and a dead worker thread.

## Architecture

Every layer is a named module except the JSON seam inside `server/`, described in
*Modules* below. A file is named for what it declares: the primary interface takes
the layer's name (`db.cppm`), a partition takes the type it declares
(`sqlite_db.cppm`), an implementation unit is `<layer>_impl.cpp` (`db_impl.cpp`).
Two partitions declare the type that gives their module its name, so their files
carry both — `client_client.cppm` and `config_config.cppm` — because the primary
interface owns the short name.

```text
src/
├── main.cpp                — entry point: load_configuration(), the config.json
│                             beside the executable or the defaults, then the
│                             listener and its exit code
├── client/                 — module cppreference.client (static library)
│   ├── client.cppm
│   │                             primary interface, re-exports both partitions
│   ├── client_client.cppm
│   │                             Client: search(), get_page_html(),
│   │                             get_page_content() (unused); the httplib
│   │                             client and its mutex hide in Client::impl
│   ├── retry_budget.cppm
│   │                             RetryBudget, request_budget_timeouts,
│   │                             caller_wait_timeouts, fits_before_deadline()
│   └── client_impl.cpp
│                             the only unit that includes httplib.h
├── server/
│   ├── module cppreference.protocol (static library) — the JSON-free vocabulary
│   │   ├── protocol.cppm          — primary interface
│   │   ├── era.cppm               — Era: Modern | Legacy | Unknown
│   │   ├── request_context.cppm
│   │   │                             RequestContext: mirrored streamable-HTTP
│   │   │                             headers
│   │   ├── request_headers.cppm
│   │   │                             RequestHeaders: the facts the admission
│   │   │                             rules inspect
│   │   └── protocol_impl.cpp      — empty; see Modules
│   ├── protocol.cpp/hpp      — dual-era MCP dispatch and validation   (seam)
│   ├── protocol_response.hpp — ProtocolResponse: body + era served under (seam)
│   ├── http_policy.hpp       — transport admission rules, free functions (seam)
│   ├── file_dump.hpp         — dump directory: queries markdown_path/html_path,
│   │                           commands reset/write                    (seam)
│   ├── http_verdict.hpp      — Verdict + the statuses/JSON-RPC code    (seam)
│   ├── http_transport.cpp/hpp — one JSON-RPC request over HTTP          (seam)
│   └── server.cpp/hpp        — listener, tool execution, wiring of the rest
├── parser/                   — module cppreference.parser (static library)
│   ├── parser.cppm
│   │                             primary interface
│   ├── html_to_md.cppm
│   │                             convert_html_to_markdown(); the fix_* passes
│   │                             are exported for the suite
│   ├── section.cppm
│   │                             Section: one markdown section + noise flag
│   └── parser_impl.cpp
│                             the only unit that includes converter.hpp
├── config/                   — module cppreference.config (static library)
│   ├── config.cppm
│   │                             primary; re-exports the section partitions
│   ├── config_config.cppm
│   │                             Config: the two constructions, four accessors
│   ├── config_error.cppm
│   │                             ConfigError: the key the bounds refused
│   ├── cache_config.cppm         — CacheConfig + its defaults
│   ├── client_config.cppm        — ClientConfig + its defaults
│   ├── content_config.cppm       — ContentConfig + its default
│   ├── server_config.cppm        — ServerConfig + its defaults
│   ├── application_config.cppm
│   │                             ApplicationConfig: the four sections
│   └── config_impl.cpp
│                             the read and merge, validate(), require_range()
├── cache/                    — module cppreference.cache (static library)
│   ├── cache.cppm
│   │                             Cache: get() query, put() command, plus
│   │                             the format-version gate in its constructor
│   └── cache_impl.cpp
│                             ~Cache() and ensure_format_version() live here,
│                             where SqliteDb is complete
└── db/                       — module cppreference.db (static library)
    ├── db.cppm
    │                             primary; imports :statement_guard without
    │                             re-exporting it
    ├── sqlite_db.cppm
    │                             SqliteDb: queries get/size_bytes/row_count
    │                             and get_meta; commands put/put_meta/clear/
    │                             vacuum/evict_expired/evict_oldest; every sqlite
    │                             pointer behind impl
    ├── sqlite_error.cppm
    │                             SqliteError: operation, code, sqlite text
    ├── statement_guard.cppm
    │                             detail::StatementGuard, module-internal
    └── db_impl.cpp
                              the only unit that includes sqlite3.h
```

One type per partition or header, named for the type. Types that used to share a
header with their users (`Era`, `RequestContext`, `ProtocolResponse`, `Verdict`,
`RequestHeaders`, the five config sections, `Section`, `SqliteError`,
`ConfigError`, `StatementGuard`, `RetryBudget`) are each a file of their own, and
each still compiles on its own. Two qualifiers: the config section partitions
import the `configuration` module, because describing a binding means naming that
library's field descriptor; and any partition whose interface names a third-party
type compiles only with that dependency built.

Four deliberate exceptions to the shape above: `Preparation` stays a local struct
inside `SqliteDb::impl::init()`, because nothing outside that function can name
it; `ToolCallHandler` is a `using` alias for the callback `Protocol`'s
constructor takes, so it stays in `protocol.hpp`; `protocol.hpp` keeps the
protocol constants (versions, `_meta` keys, error codes) beside `Protocol`,
since they are values rather than types; and `protocol_impl.cpp` is
an empty implementation unit, present only because a target needs a source
outside the module file set.

Namespaces match folder structure: `cppreference::client`,
`cppreference::server`, etc. The module name follows the folder, not the
namespace: `Era` is in `cppreference.protocol` and still named
`cppreference::server::Era`.

## Modules

`cppreference.db`, `cppreference.parser`, `cppreference.protocol`,
`cppreference.config`, `cppreference.cache` and `cppreference.client` are named
modules. Each is a static library target: a module's partitions must share one
target, and one target cannot hold two modules where one imports the other, so
the layer is the unit of both packaging and build order.

- **No third-party type crosses an interface.** A module cannot export an entity
  its importer cannot see, and `sqlite3_stmt*`, `httplib::Client` and
  `nlohmann::json` are all owned by their headers. `SqliteDb` and `Client`
  therefore hold a `struct impl` by `unique_ptr`, with the destructor declared in
  the interface and defaulted in the implementation unit — the one thing a
  `unique_ptr` to an incomplete type insists on. `Cache` declares its destructor
  the same way for a smaller reason: its `unique_ptr<db::SqliteDb>` points at a
  type importers receive complete, so an inline defaulted destructor would compile
  at their destruction sites too — checked by flipping it and building a consumer
  that imports only `cppreference.cache`. Out of line, the pimpl is destroyed by
  one compiled sequence instead of one instantiated into every importer.
- **A global module fragment belongs to one unit, only.** An implementation unit
  does not inherit the includes its interface wrote in its own GMF, so
  `std::string_view` in a method signature has to be included where the
  definition is, even though the interface above it already included it. Every
  unit converted from a `.cpp` that used to lean on the header it included hit
  this; clang names the fix exactly (`missing '#include <__fwd/string_view.h>'`),
  and each implementation unit now lists what its own signatures use.
- **Internal helpers keep internal linkage, and it is not decoration.** A
  non-exported entity at namespace scope in a module still has module linkage, so
  it emits a symbol: `SqliteDb::get` appears in `nm` as a `T` carrying the
  module's `W` markers. The helpers that belong to no interface — the
  `fail`/`check`/`bind_*` family and its neighbours in `db`, `cache`, `client`
  and `config` — sit in an unnamed namespace inside the layer namespace and show
  up as a lowercase `t` instead, while `parser` gets the same effect from `static`
  at namespace scope. Removing either spelling as redundant would put every
  internal helper into the object's symbol table, so both stay. Measured
  2026-11-30 with `nm cmake-build-debug/lib/libcppreference_db.a` and
  `.../libcppreference_parser.a`.
- **A partition the primary imports without re-exporting keeps a type
  module-internal while leaving it its own file.** `:statement_guard` is the one
  that remains (it names `sqlite3_stmt*`). It has to be an *interface* partition,
  for a dull reason: only an interface partition may carry `export`, and CMake
  (policy CMP0211) forbids listing one file both in `add_library()` and in the
  `CXX_MODULES` file set.
- **The firewall is a build step, not a paragraph.** `tests/module_firewall.cpp`
  imports all six modules with no include directories at all — no `src/`, no
  `sqlite3.h`, no `converter.hpp`, no `httplib.h`, no `json.hpp` — and then uses
  them: rows in and out of the store, a page converted, defaults read from a
  `Config`, a `Client` constructed. It runs as the `module_firewall` ctest case.
- **What that check proves, and what it does not** — measured, not assumed.
  It proves the interfaces are self-sufficient: no consumer needs a third-party
  include path, and no third-party type needs to be *complete* at an import site.
  It does not prove that no third-party type is ever nameable there. Planting
  `sqlite3* raw_handle() const;` in the exported `:sqlite_db` partition left both
  the library and the firewall building (2026-11-29): clang records a forward
  declaration for a global-module type in the BMI, so a bare pointer slips
  through. A by-value member, a base class, or an inline body touching the type
  would not. Closing the pointer case needs a textual guard over the interface
  files, which is a lint rather than a compile check and is not in place.
  Nor does it prove a partition is unreachable: not re-exporting `:statement_guard`
  hides the name from `import cppreference.db;`, but a consumer may still write
  `import cppreference.db:statement_guard;` and get the class. That class is only
  usable with `sqlite3.h` in hand, so the boundary holds in practice rather than
  by inaccessibility — the distinction matters when read as a security property.
- **Headers on the seam import.** `server.hpp`, `protocol.hpp`,
  `protocol_response.hpp` and `http_policy.hpp` are still headers and each writes
  an `import` for the modules it names, because a header cannot forward-declare
  across a module boundary and `Server` holds `Config`, `Client` and `Cache` by
  value. That is the same pattern the config section types use for the
  dependency, and it needs the providing library linked by every target that
  includes those headers. `file_dump.hpp` is a header of free functions beside
  `http_policy.hpp` for a different reason: the file system is the seam, and the
  suite's `FileDumpTest` drives the reset and the write against a temporary
  directory with no server, no socket and no page.
- **The seam is JSON, and it is deliberate.** `Protocol`, `ProtocolResponse`,
  `Verdict` and the transport each carry a `nlohmann::json` through a signature.
  They stay header-based until a firewall over the JSON is designed the way the
  dependency designed `json_view` and `json_writer`; `cppreference.protocol` is
  the part of that layer that needed no JSON, and the module is where the rest
  lands.
- **Import what you name.** A translation unit that names `db::SqliteDb` imports
  `cppreference.db` itself rather than relying on a header it includes to do it.
  `tests/cache_tests.cpp` is the clearest case: it imports both layers it
  touches and includes `sqlite3.h` on its own, because its fixtures build stores
  by hand and the module deliberately no longer hands that header out.
- **IDE tools must match the compiler.** See *Build*: named modules need upstream
  LLVM, and clangd/clang-tidy must be the same toolchain that produced the `.pcm`
  files, or they fail on builtin headers before they ever reach an import.

## MCP Protocol

Dual-era server, as described by the 2026-07-28 backward-compatibility
rules. The era is chosen per request: `params._meta` carrying
`io.modelcontextprotocol/protocolVersion` means modern, anything else
means the legacy handshake.

Modern era (stateless):

- Methods: `server/discover`, `tools/list`, `tools/call`, `ping`.
  `initialize` returns `-32601` here; send `server/discover`.
- `params._meta` must also carry `clientInfo` and `clientCapabilities`.
- Results carry `resultType`; discover and list results also carry `ttlMs`
  and `cacheScope`.
- Streamable HTTP requires `Accept: application/json, text/event-stream`
  and mirrors body fields into `MCP-Protocol-Version`, `Mcp-Method`, and
  `Mcp-Name` (for `tools/call`). Mismatches return `-32020`.
- Unsupported revisions return `-32022`, whose `data.supported` lists the
  modern and legacy revisions so a client can fall back. Version support is
  checked before header mirroring, so an old revision reaches `-32022` even
  when the mirrored headers are absent.
- `server/discover` advertises only `2026-07-28` in `supportedVersions`; a
  modern client learns about the legacy revisions from the `-32022` payload,
  not from discover. Both lists are built in `protocol.cpp` from
  `modern_supported_versions()`, the discover one being the prefix the error
  list extends, so they cannot drift apart. A test locks the invariant:
  discover must never promise a revision `-32022` refuses.

Transport admission (`src/server/http_policy.hpp`, run in the server's
pre-routing handler before any body is buffered):

- `POST` only, otherwise 405. `Accept` must list `application/json` and
  `text/event-stream`, or `*/*`, otherwise 406. `Content-Type` must be
  `application/json`, otherwise 400.
- `Content-Length` is required. Chunked and length-less bodies are rejected
  with 411 because cpp-httplib bounds only Content-Length bodies; over 1 MiB
  returns 413.
- Every transport rejection is a JSON-RPC error object (`-32600`), never a
  bare text body.

Legacy era (initialize handshake — what OpenCode sends unless its
`protocol` is set to `auto` or `2026-07-28`):

- `initialize` negotiates `2025-11-25`, `2025-06-18` or `2025-03-26`,
  echoing the requested revision or answering with the newest.
- `tools/list` and `tools/call` strip modern-only fields (`resultType`,
  `ttlMs`, `cacheScope`, `_meta`).
- No `Mcp-Session-Id` is issued; sessions are optional in that revision.
- Header mirroring is not enforced.

HTTP status mapping differs by era: modern errors map `-32601` to 404 and
parameter/header errors to 400, while legacy errors return 200 so the
client can read the JSON-RPC body. Framing errors (`-32700`, `-32600`) are
resolved before the era is consulted, so they answer 400 in both eras.

`Era::Unknown` marks a failure the dispatcher never reached — a body that is
not a JSON-RPC request, or that does not parse at all. Such a request never
named a revision, so no era can be claimed for it. Unknown shares the strict
(modern) mapping: the 200 accommodation belongs to clients that announced a
handshake era. `params` not being an object is different — params cannot hold
`_meta`, so that request is `Era::Legacy` by definition, not by absence of
evidence.

## Threading

- **HTTP client**: a `std::mutex` protects the shared `httplib::Client`
  during `Get()` calls. Both now live in `Client::impl`, behind the module
  interface rather than in it, and the client is a `unique_ptr` created once — in
  `impl`'s constructor, from the base url and timeout the interface still holds.
- **Cache**: its two operations — the `get()` query and the `put()` command — are
  `const` and take the same `mutable std::mutex`. `get()` takes the lock once,
  covering the periodic TTL sweep and the read together; taking it twice left a
  gap for a concurrent `put()`. The store is `SqliteDb`, a handle whose methods
  are all `const` because the writes go through the `sqlite3*` pointer, so
  `const` here means "the Cache object does not change", not "the database does
  not change". `get_call_count_` is a `mutable std::atomic`: a sample counter,
  not state.
- **Server logging**: `static std::mutex log_mutex_` prevents interleaved
  output from concurrent thread pool workers. `log_message` takes a
  `std::string_view`, and messages are built with `std::format`.
- **Thread pool**: Worker threads process `handle_tools_call_sync` tasks with
  a timeout of `client::caller_wait_timeouts` × client timeout. The client
  stops retrying on its own, shorter budget (see *Rate Limit Handling*), so
  this wait is the last resort for a request wedged inside cpp-httplib rather
  than the normal end to a backed-off retry loop.
- **`Server::shutdown()` stops the listener and destroys nothing.** The thread
  inside `run()` owns the `httplib::Server` until `listen()` returns, and that
  loop writes its own members on the way out — `stop()` is the last thing its
  scope guard does. Clearing `http_server_` inside `shutdown()` therefore freed
  the object from under that thread; AddressSanitizer reported it as a
  heap-use-after-free the first time `IntegrationTest` stopped a server it had
  started on another thread. `~Server()` is what destroys the member, so a caller
  that threaded `run()` joins that thread before letting the `Server` go. The
  public method now does only what the signal handler already did in production.
- **SQLite**: Opened with `SQLITE_OPEN_FULLMUTEX`; the `Cache` mutex still
  serializes all access, so the mutex mode is a second line of defence
  rather than the only one.
- **html_md parser**: Thread-safe — concurrent `convert()` calls on the
  same `Converter` instance use per-call stack state (no mutable members).

## Parser Design

### Public API

- `convert_html_to_markdown(const std::string& html) → std::string` —
  single entry point, processes HTML → markdown.

### html_md Library (FetchContent)

- Fetched from `https://github.com/AbstractSoft/html_md.git` via CMake
  FetchContent.
- Only the sources are downloaded: `SOURCE_SUBDIR no-cmake` keeps
  upstream's CMakeLists (and its example target) out of the build, so the
  root CMakeLists defines the `html_md` target itself.
- Powered by gumbo-parser (HTML5 parser, Apache 2.0).
- Thread-safe: concurrent `convert()` calls on the same instance.
- Converts: headings, paragraphs, lists, links, images, code blocks,
  blockquotes, tables.
- Custom tag handlers via `setTagHandler()`.
- Built as `libhtml_md.a`, linked PRIVATE by `cppreference_parser`: the converter
  header belongs to that module's implementation unit, so the executable inherits
  the link but never the include directory. `gumbo` is private to `html_md` the
  same way.

Two upstream defects are worked around in that module's passes rather than
patched in `_deps/`, which a reconfigure would overwrite:

- `Converter::codeBlock()` builds its fence from `max_backticks + 1`, which is
  one backtick for ordinary C++ and no fence at all. `repair_code_fences()` is
  the workaround; the upstream fix is `std::max(3, max_backticks + 1)`.
- `Converter::table()` writes the delimiter row in its `<thead>` and bare `<tr>`
  branches, but not in the `<tbody>` one — and HTML5 parsing puts every
  cppreference `<tr>` in an implicit `<tbody>`, so that branch is the only one
  that ever runs. Every table therefore arrived without a delimiter row.
  `repair_tables()` is the workaround; the upstream fix is to write the
  delimiter row after the first `<tbody>` row as well.

Neither is worth a local patch of a fetched tree: the checks that would catch a
regression are the parser suite and the dump lint, and both run against this
repository.

### gumbo-parser (FetchContent)

- Fetched from `https://codeberg.org/gumbo-parser/gumbo-parser.git`
  v0.13.2 via FetchContent.
- C99 HTML5 parser, Apache 2.0.
- Meson-based project with no `CMakeLists.txt`, so
  `FetchContent_MakeAvailable()` only downloads it; the root CMakeLists
  globs `src/*.c` into a `gumbo` static library (`C_STANDARD 99`).
- Handles HTML5 parsing with proper DOM tree construction.

### Post-Processing (parser_impl.cpp)

- `fix_urls()` — rewrites `(/` relative URLs to full
  `https://www.cppreference.com` URLs.
- `fix_cpp_spacing()` — inserts spaces after C++ keywords (`template`,
  `class`, `namespace`, `using`, `typedef`) when followed immediately by
  an alpha character.
- `fix_mathjax()` — strips the escaped LaTeX cppreference emits alongside its
  plain-text rendering (`\\(\\scriptsize O(N)\\)O(N)` becomes `O(N)`), drops a line
  that was nothing but such a fragment, and rejoins a line the removal cut in half.
  The needles and the LaTeX alphabet are named constants at the top of the pass,
  and `split_lines()` / `join_lines()` / `erase_all()` are shared helpers rather
  than inline loops.
- Noise filtering: removes navigation headings, tool links, view links,
  action links, variant links, search links, "In other languages",
  categories, edit links, nav list items, and navigation table rows. The
  substring tests are a `noise_fragments` table tested by one `any_of`, and the
  single-character cases (a bare `#`, an orphaned `:` `;` or `,`) look up in a
  string constant instead of comparing one by one.
- **Validity passes**, in the order `convert_html_to_markdown` applies them. All
  of them track fence state, because code is not prose to reformat:

  - `repair_code_fences()` — html_md marks a code block with `max_backticks + 1`
    backticks, which is **one** for ordinary C++, so every example arrived as loose
    text in which `#include <vector>` parses as a heading. These markers become
    a proper three-backtick fence tagged `cpp`, and a block left open by the
    extraction is closed rather than allowed to swallow the rest. The machine
    trusts local evidence over document-wide parity: a heading closes an open
    block, a marker glued to a table row is split, and a marker with nothing to
    fence is dropped, because one stray marker otherwise inverts code and prose
    for the rest of the page while leaving the count even.
  - `fence_unmarked_code()` — some declarations reach us with no `pre` element at
    all. A run of them is fenced; a single ambiguous line is not, because
    inventing a code block out of prose is the worse mistake.
  - `fix_empty_links()` — `[atomic_bool](<>)` keeps its label and loses its
    destination, so the syntax goes and the text stays.
  - `fix_angle_bracket_labels()` — a label like `[<charconv>]` is eaten as an HTML
    tag by a renderer; it becomes a code span.
  - `unwrap_citation_links()` — footnote markers point at a references block the
    extraction trimmed, so the anchor goes and the marker stays. Links to a
    section that survived are kept.
  - `tidy_text_lines()` — tabs become spaces anywhere; trailing spaces go outside
    code only, since inside an example the spacing belongs to the code.
  - `fix_list_structure()` — cppreference builds its description lists out of
    divs, so a marker arrives alone on its line with the item text below it, and
    a nested item can arrive under a flattened table row with nothing to nest
    under. Marker and text are joined, the gap inside one list is closed (an
    ordered list restarts its numbering after a blank line), and an orphaned
    item loses its indent.
  - `repair_tables()` — html_md renders a `<tbody>` table as bare pipe rows and
    never writes the delimiter row, so every table arrived as prose full of
    stray bars: Parameters, Member types, Member functions, Constants, the
    invalidation tables and the defect reports. The rows are rebuilt into a GFM
    table. A row continues on the next line only while the previous one left a
    cell open (no trailing bar), which is the converter's mark for a cell that
    held block content, joined back with `<br>`; a bar is a separator only at
    the row edge or after whitespace, so `operator|=` stays one name and is
    escaped; a column that is a lone `-` on every row is the separator column
    and goes; rows are padded to the widest so GFM's drop of the cells past the
    delimiter row loses nothing. A label row becomes the header only when the
    block has more than one row and every cell is a short label — cppreference
    writes no `<th>` at all, so this is the only evidence there is, and the
    cost of a wrong guess is bold text, never lost content. A group heading the
    converter swallowed into a row (`| ##### Observers |`) cannot live in a cell
    and closes the table above it.
  - `renumber_headings()` — the extractor writes `# title` above the page's own
    `###` sections, skipping two levels; sections drop one level so the outline
    is continuous.
  - `fix_in_page_links()` — a target such as `(<#Member_types>)` is a MediaWiki
    anchor, while the delivered headings produce GitHub-style anchors, so every
    one of those links is dead where it lands. A destination is read as the text
    between `<` and `>`, with any title after it, so a link that carries one is
    still rewritten. The target becomes the anchor the heading really generates;
    when no heading matches (the section was trimmed as noise), the text stays
    and the link goes.
  - `finalize_markdown_layout()` — at most one blank line between blocks (inside
    a fence they are content), room around every fence, none at the edges, and
    exactly one trailing newline. It also owns the blank line a list needs on
    both sides, since CommonMark folds a list glued to the paragraph above it.

  `.markdownlint.dumps.json` records the rules exempted from the dump lint, and
  the two rules whose style is stated rather than switched off, each with its
  reason; the check itself is under *Checking the generated markdown*.

- Section extraction: finds the first useful `###` section (Template
  parameters) through the last useful section.
- **Section trimming**: analyzes markdown from the end, identifies noise
  sections (See also, External links, References, Categories, Navigation,
  Tools, etc.) versus relevant sections (Example, Defect reports, Notes,
  Member functions, etc.), and removes trailing noise sections.
- Blank line normalization: see `finalize_markdown_layout()` above. The older
  string-level collapse of 3+ to 2 is gone; it was not fence-aware and could
  eat a blank line inside an example.

### Checking the generated markdown

`dump_files` writes each page the server answers to `files/` **beside the
executable** — `<title>.md`, plus `<title>.html` when the page was fetched. Those
files are the evidence that the converter is producing valid markdown: they are
linted, and they never enter the repository, because `.gitignore` names the
directory and both extensions.

**The directory describes one run.** `Server::run()` empties it when
`dump_files` is on, before the listener starts, so the dump of a page is always
the output of the build that is running. Nothing else would ever replace those
files: a page served from the cache is not converted again, so without the reset
`files/` would hold current output beside dumps written by builds that no longer
exist, with nothing to tell them apart. Measured 2026-12-01, before the reset:
one stale batch in `out/Debug/files` produced 881 findings while the four dumps
that build had written were clean. `file_dump::reset()` in
`src/server/file_dump.hpp` does the work — a command, so it returns nothing and
throws `file_dump::FileDumpError` with the path it could not clear or write; the
log line names a dump through the `markdown_path()` query beside it, not through
a value the write handed back. `file_dump::write()` writes the pair, and a cache
hit says so — the store holds the converted markdown, not the page, so that dump
has no `.html` and its log line says `cache hit; no .html` rather than looking
like a half-finished write.

Measured 2026-12-01 on seven real pages converted offline from saved HTML —
`std::span`, `std::vector`, `std::jthread`, `std::format`'s `format`, `to_string`,
`std::atomic` and `std::experimental::ranges::sort` — **zero findings** under
`.markdownlint.dumps.json`. That corpus is what the rules were tuned against, so
re-run the check after any change to the passes.

```bash
cd out/Debug && ./cppreference-mcp &
lookup() {
  curl -s -X POST http://127.0.0.1:8082/ \
    -H 'Accept: application/json, text/event-stream' \
    -H 'Content-Type: application/json' \
    --data "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",
      \"params\":{\"name\":\"cppreference-lookup\",\"arguments\":{\"query\":\"$1\"}}}"
}
lookup 'std::vector'
pkill -f 'out/Debug/cppreference-mcp'
markdownlint --config .markdownlint.dumps.json 'out/Debug/files/*.md' 2>&1
```

The one case the reset cannot cover is a server that was already running when the
passes changed: it keeps the directory it cleared at its own start until it is
restarted. Restart before reading a finding there as a defect in the current
passes.

`markdownlint` writes its findings to **stderr** and leaves stdout empty, so
piping it to `wc -l` reports zero on a run that found hundreds. Redirect `2>&1`
when counting — the same trap as `ctest` exiting 0 with nothing registered.

Two things that follow from cppreference rate-limiting, and both were learned the
slow way here:

- A lookup costs exactly one upstream request per uncached topic — the search
  runs every call and only the page fetch is cached, so a warm call is cheap but
  not free. Nothing else in the design needs the network, and the test suite
  uses a mock for that reason.
- The cache stores the converted markdown, not the HTML, so a cached row cannot
  be re-rendered — the `.html` dump written beside the `.md` is what makes an
  offline re-conversion possible. The validity passes are markdown-to-markdown,
  though, so **a change to them is verified against the dumps already on disk**
  before any request is spent on a new one.

### Key Design Decisions

### Search Strategy

- Uses the HTML search page (`/index.php?title=Special:Search`) instead
  of the broken MediaWiki JSON search API (which fails on `::` queries).
- **A search that redirects has already answered.** MediaWiki sends a 302
  straight to the article when a term names one page uniquely, so the search
  client runs with `set_follow_location(false)` and reads `Location` as the title.
  Following that redirect — which one shared client used to do — lands on the
  article, where the first `/cpp/` links are the site's own navigation:
  `std::ranges::sort` became "C++ compiler support", `::` became "C++ language",
  `std::` became `std::rank`, each a real page served with `isError: false` and
  nothing to hint at the mistake. A redirect to a non-article path (host
  canonicalisation) is still followed and read as a listing.
- The page is scanned for links only when it holds `mw-search-result` markup.
  Without that marker there are no results, and inventing a title out of whatever
  links a page contains is the bug above.
- Hrefs and `Location` values go through `title_from_href()`: percent-decoded
  first, then stripped of fragment and query. The site writes
  `user_literal#Standard_library` with `%23`, and the raw href reached cache
  keys and a dump named `cpp_language_user_literal%23Standard_library`. Exported
  for the suite, the way the parser exports its validity passes.
- Regex extracts `/cpp/...` hrefs from search results.
- Returns the first `cpp/` path (e.g., `cpp/container/vector`).
- Template arguments are stripped before the query (`std::shared_ptr<int>`
  becomes `std::shared_ptr`).
- A search that finds nothing is the end of it: the tool answers `isError` with
  the query it could not resolve. It used to fall back to a hand-written table
  of sixty-odd names plus a namespace guess, which invented page titles the
  search had refused and went stale as the site moved.

### Page Content

- Fetches rendered HTML directly via `get_page_html(title)` — no wikitext
  processing needed.

### Cache Eviction

- **Before insert**: `put()` runs `evict_expired()`, then `enforce_size_limit()`,
  then inserts, so the store is brought under `max_size_mb` before the new row
  lands.
- **Counted once, not looped**: `rows_to_evict = min(rows, ceil(overage /
  avg_row_bytes) + 1 + rows / 10)`, with `avg_row_bytes = max(used / rows, 1)`.
  The previous shape deleted one row and re-read the size in a loop, and since
  `size_bytes()` is `page_count * page_size` and a `DELETE` only moves pages to
  the freelist, an exhausted table left it spinning forever without reclaiming
  anything.
- **Empty-but-large store**: if `rows == 0` the pass returns. Pages that are free
  but still counted by `page_count` are a `VACUUM` question, not one to make
  mid-request — which is why the version-mismatch clear vacuums at startup.
- **TTL expiration**: `evict_expired()` also runs every `evict_check_interval`
  `get()` calls (default 50) via an atomic counter; a zero interval is clamped
  to 1 rather than becoming a division by zero.

### HTTP Client

- `std::unique_ptr<httplib::Client>` — single instance for the lifetime
  of `Client`.
- Browser User-Agent to avoid 403 responses from cppreference.com.
- Connection keep-alive (no per-request teardown).
- Retry loop with configurable delay on 429/503 and connection failures.

## Dependencies

Fetched at configure time via CMake FetchContent:

- `nlohmann/json` v3.11.3 (JSON)
- `yhirose/cpp-httplib` v0.16.0 (HTTP client, SSL-enabled)
- `AbstractSoft/thread_pool` (async task queue) — its own `CMakeLists.txt`
  redirects the archive, library and runtime output directories to
  `${CMAKE_BINARY_DIR}/../out/<config>`, so its build would otherwise drop
  `libthread_pool.a` and `thread_pool.hpp` next to our executables. `CMakeLists.txt`
  pulls the archive back to `<build>/lib`. Keep it that way: the archive is a link
  input for two targets, and the `POST_BUILD` delete that used to clean `out/` up
  removed it between the two links, so a clean build failed on the second.
- `AbstractSoft/configuration` v2.0.4, pinned by tag (JSON config loading) — a
  compiled, module-based library since its 2.0 migration. Not header-only any
  more: it builds as `libconfiguration.<major>.dylib`, a consumer writes `import
  configuration;` and links the library, and nlohmann stays a private dependency
  inside it, so importing the module puts no JSON header on a consumer's include
  path and instantiates no JSON template there. The version is read from the
  fetched `project()` line, so the artifact name follows the pin without a second
  edit here. See *Configuration* for the target wiring.
- `AbstractSoft/html_md` (HTML-to-markdown converter, Apache 2.0)
- `gumbo-parser` 0.13.2 (HTML5 parser, Apache 2.0) — fetched directly,
  not through html_md's own declaration

System:

- SQLite3
- OpenSSL (required by cpp-httplib)

## Configuration

`config.json` lives **next to the executable** and nowhere else. The build
copies it into the output directory, which is why that is the only place it is
looked for: a working directory is not a configuration decision, and reading one
would make the same binary behave differently depending on how it happened to be
launched. Sections and keys are both optional: `cache`, `client`, `content` and
`server` all fall back to their defaults, and so does any single key inside them.
Everything that is present is validated at startup.

When the file is not beside the binary, `main` builds the configuration through
`Config()` and warns on stderr, naming the path it looked at: every section and
key comes from the defaults, which is exactly what an empty document yields, and
the server starts. A file that is there but does not parse is still fatal — the
operator meant to configure the process. A path handed to `Config` explicitly must
exist too; only the location `main` searches falls back.

```json
{
    "cache": {
        "enabled": true,
        "path": "./cache.db",
        "default_ttl_seconds": 86400,
        "max_size_mb": 50
    },
    "client": {
        "base_url": "https://en.cppreference.com",
        "timeout_seconds": 30,
        "rate_limit_retry_delay_ms": 1000,
        "max_retries": 3
    },
    "content": { "dump_files": true },
    "server": { "thread_pool_size": 10, "http_port": 8082 }
}
```

- The document above is the **shipped `config.json`**, and it raises three values
  above what the section structs default to: `default_ttl_seconds` is 86400 here
  against a default of 300, `timeout_seconds` is 30 against 10, and `dump_files`
  is `true` against `false` — a developer checkout wants a warm cache, a patient
  client and a page it can read. Every other key here equals its default.
  `README.md` carries the full table of keys, defaults and accepted ranges; this
  file keeps the reasons, starting with why a default lives on the struct rather
  than in a table.
- A **relative path** named in the file — `cache.path`, and the `files/`
  directory `dump_files` writes to — resolves against the executable's
  directory, not the working directory. Same rule as above: honouring a working
  directory would let one binary open a different cache depending on how it was
  launched. An absolute path is taken as written.
  `config::executable_directory()` is the single place that asks the platform
  where the program lives; `main.cpp` used to keep its own copy of that.
- Default values live on the section structs as member initialisers, one value
  per field, in the same partition as the field. `Config` starts from those and
  lets the document overwrite only the keys it names: `get<Section>()`
  value-initialises the section, so the initialisers are in place, and the
  library's `bind_member` skips a member the document does not mention. An absent
  key therefore keeps its initialiser instead of becoming zero, false or empty.
- The bounds a written value must satisfy live in `validate()`, in the config
  implementation unit, next to `require_range()`. They describe what a *file* may
  say, not what the struct holds, so the two are deliberately apart: the struct
  answers "what happens when the key is absent", the bounds answer "what may the
  key say". A value outside its bounds throws `ConfigError`, whose message carries
  the full key path and whose `key()` names the same path without reading it out
  of a string, so the operator learns which line of the file to look at.
- `Config()` runs the same `validate()` over the structs' own values, so a
  default that drifted out of its range fails at startup, and in the suite, not
  only when a file happens to name that key. This is runtime rather than the
  build-time `static_assert` that used to walk the table: the table is gone, and
  a `consteval` check beside the structs would have to repeat the bounds the
  validation already states.
- Every validated value must be positive; the bounds are `size_t` and each
  field has a lower and an upper limit (`require_range()`, in the config
  implementation unit):
  `default_ttl_seconds` 1..86400, `max_size_mb` 1..1024,
  `timeout_seconds` 1..3600, `rate_limit_retry_delay_ms` 1..60000,
  `max_retries` 1..10, `thread_pool_size` 1..256, `http_port` 1024..65535.
  The floor of 1 means retries cannot be disabled from configuration.
- An upper bound is mandatory on every `size_t` field. A negative number no
  longer needs it: since 2.0.2 the library checks that a value fits the target
  integer type before it converts, so `-5` into a `size_t` is refused on the read
  where it once wrapped to a huge value and was caught by the upper bound. That
  bound is still the only thing standing between a file and a TTL of a hundred
  years, so every row keeps both ends.
- `http_port` carries JSON-RPC over POST `/` and must be 1024..65535. The
  stdio transport has been removed: port 0, which used to select it, is
  rejected, and `Server::run()` is HTTP-only.
- `dump_files` → writes each answered page as `<title>.md` (and `<title>.html`
  when the page was fetched) to the `files/` directory beside the executable, and
  empties that directory at start-up, so it describes one run — see *Checking the
  generated markdown*

### The configuration dependency

The library is a named module, so the sources use it the way any module consumer
does. There is no `#include "configuration.hpp"` in this project any more.

- The config implementation unit writes `import configuration;` and works with
  `configuration::configuration` — the class name lost its capital in the 2.0
  rename. Reads go through `get<T>(key)`, which value-initialises the target and
  leaves a member the document does not mention untouched; the section defaults
  rely on exactly that property.
- Read and write are two constraints since 2.0.3, `readable` and `storable`, not
  one. That split is what lets a `const char*` be stored while only readable
  types are read back, and every `get<CacheConfig>()` sits on the readable side.
  A character type is neither: `set("k", 'c')` used to store 97, and now a `char`
  field is refused at the call site.
- A key is a dot-separated path whose segments must all be non-empty, since 2.0.3:
  `"cache."`, `".cache"` and `"cache..ttl"` throw where they once read the parent
  or wrote an empty member. This project reads under four section keys — `cache`,
  `client`, `content`, `server` — so a typo is an error at startup instead of a
  section that quietly kept its defaults.
- Each section partition imports the module too, because `fields()` names
  `configuration::field{.name = ..., .ptr = ...}`. That descriptor is the one part
  of the interface a binding consumer cannot avoid. The `Reflectable<T>` base is
  gone: a type is bindable when it has `fields()`, and nothing else.
- Failure is `configuration::error`, which derives from `std::runtime_error`, so
  `main`'s existing handler and the tests' `catch (const std::runtime_error&)`
  still cover it. Its messages chain the key and the field and spell `field` in
  lowercase, which is what `ConfigTest` matches on:
  `key 'cache': field 'enabled': configuration: expected a boolean, found null`.
- `nlohmann::json` no longer appears in the module interface at all. The library
  reads and writes JSON through opaque handles compiled once into the shared
  library, so the config module could not name a JSON type even if it tried. This
  project still fetches nlohmann for itself: the protocol, server, transport and
  client sources name `nlohmann::json` in their own declarations.
- The upstream `CMakeLists.txt` is not processed. It would define a second
  `create_output_dir` target (thread_pool defines one), fetch a second GoogleTest,
  and drop the dylib in its own `out/` tree. `SOURCE_SUBDIR no-cmake` stops
  `FetchContent_MakeAvailable()` after the download, and this project compiles the
  fetched sources into its own `configuration_lib` target — the pattern already
  used for gumbo and html_md. The `.cppm` files are collected by a glob and go in
  through the `CXX_MODULES` file set, so a new partition upstream needs no change
  here; `configuration_impl.cpp`, the one unit that includes `json.hpp`, is the
  only source named in `add_library()`.
- Because the dependency is compiled, the config layer links it:
  `cppreference_config` links `configuration::configuration` `PUBLIC`, because its
  section partitions name `configuration::field` in their `fields()` bodies. An
  executable links `cppreference_config`, not the dylib itself: `cppreference-mcp`
  and `cppreference-mcp-tests` both do, and neither names
  `configuration::configuration` on its own link line.

## SQLite Schema

```sql
CREATE TABLE IF NOT EXISTS cache (
    key TEXT PRIMARY KEY,
    content TEXT NOT NULL,
    expires_at INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS meta (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL
);
```

- `key`: `page:<title>` (e.g., `page:cpp/container/vector`)
- `content`: Parsed markdown
- `expires_at`: Unix timestamp (seconds)

### The cache is versioned, because it holds converter output

`meta.converter_format_version` records which build wrote the rows. The store does
not hold pages, it holds what a particular converter made of them, so a row from
an older build is not old data — it is output this build would no longer produce,
and a client cannot tell it from a fresh answer. `Cache`'s constructor compares
the recorded version with `cache::converter_format_version` and clears the rows
on a mismatch; a store with no recorded version is treated the same way, since
that is the shape of every file written before the check existed. `clear()` drops
`cache` and leaves `meta` alone, so the next start does not clear again.

Clearing is followed by one `vacuum()`, and that is not tidiness: a `DELETE` moves
pages to the freelist and leaves `page_count` alone, and `size_bytes()` is
`page_count * page_size` — the number every write is measured against. An
emptied-but-unreclaimed store therefore reads as full to every later write, which
evicts the rows written after it, for as long as their TTL lasts. Measured
2026-12-01 in WAL mode on the schema above: 100 rows of 20 KB gave 503 pages and
2 060 288 bytes; `DELETE FROM cache` changed neither; `VACUUM` gave 3 pages and
12 288 bytes. The reclaim is a start-up act, which is where `ensure_format_version()`
runs; `enforce_size_limit()` still declines to vacuum mid-request, and an
empty-but-large store is its documented early return.

`Cache::cleared_on_open()` reports whether this open cleared the store, and
`Server::run()` logs it, because a run of cache misses that nobody logged reads
as a broken cache rather than as a build that replaced the rows' output.

The discipline is one line: **a change to a parser pass bumps
`cache::converter_format_version`.** Forgetting it is invisible for a day and
then wrong — the old rows survive until their TTL expires and read as current
answers in between.

### Handle lifecycle

Two rules keep the SQLite layer honest, both of them learned the hard way:

- **Read a column before `sqlite3_reset`.** The pointer `sqlite3_column_text`
  returns is only valid until the statement is reset. Resetting first makes
  every read return nothing: `get()` always missed and eviction never saw the
  cache grow. `read_counter()` and the statement guard exist so no call has to
  remember the order.
- **A throw from `impl::init()` releases what it opened.** A constructor that throws
  never runs its destructor, and `sqlite3_open_v2` can hand back an allocated
  handle even while reporting failure. Without the release, each failed
  constructor leaked roughly 170 KB: 5 000 failures reached 850 MB of resident
  memory, and LeakSanitizer counted 36.7 MB of indirect leakage in 300 objects.
  With it, the loop is flat at 3 MB and the sanitizer is silent. Those numbers were
  taken with LSan on, which it is not by default on this platform — see
  *Build* for the `ASAN_OPTIONS=detect_leaks=1` run that reproduces the check.

### Command Query Separation

The rule for the whole project, not only the storage layer: **a method either
answers or acts, and its signature says which.** Every layer follows it, and the
two seam helpers beside `server/` do too.

- **Queries** return a value and change nothing: `SqliteDb::get()` and
  `get_meta()` → `std::optional<std::string>`, `size_bytes()` and
  `row_count()` → `size_t`, `Client::search()` and `get_page_html()` →
  `std::optional`, `RetryBudget::has_room_for()` → `bool`,
  `file_dump::markdown_path()` → `std::filesystem::path`.
- **Commands** act and return nothing: `put()`, `put_meta()`, `clear()`,
  `evict_expired()`, `evict_oldest()`, `Cache::put()`, `file_dump::reset()`,
  `file_dump::write()`, `Server::run()`, `Server::shutdown()` are all `void`.
  A count or a path that exists only for a log line comes from a query instead —
  `reset()` used to return how many entries it removed, and that is exactly the
  value a caller can ignore while reading the write as a success.
- **A command's failure is a custom exception, from this project.**
  `db::SqliteError` (operation, sqlite3 result code, sqlite3's own message),
  `config::ConfigError` (the key path, plus the sentence the bound wrote),
  `file_dump::FileDumpError` (operation and path). Each derives from
  `std::runtime_error`, so `main()`'s one handler still ends startup for all of
  them. Nothing throws bare `std::runtime_error` or `std::invalid_argument`: a
  caller who wants to distinguish a bad port from a closed socket should not have
  to read a string to do it.
- **Nothing returns `bool` to mean failure.** That is precisely how the `get()`
  reset-before-read bug survived: every caller was content that nothing crashed.
- **Absence is not failure.** A key that is missing or expired answers
  `std::nullopt`; only an operation that could not run throws. Conflating them
  would make the server unable to tell a cache miss from a broken store, and it
  would turn every miss into an exception on a path that runs for all traffic.
- **One exception is outside the rule, deliberately.** The reading failures
  reported by the configuration dependency arrive as `configuration::error`, that
  library's own type. Wrapping it would discard the key path it already names, so
  the boundary stays as it is: `ConfigError` for what this project's bounds refuse,
  `configuration::error` for what the file itself is not.
- **A command states its precondition when it can do damage.**
  `file_dump::reset()` is the only function here that deletes a tree, so it
  refuses an argument with no absolute path, and a final component that is a
  symbolic link or a non-directory, throwing `FileDumpError` rather than guessing.
  Both cases are reachable: `resolve_data_path()` falls back to a
  working-directory-relative path when the platform cannot report where the
  executable lives, and an operator who symlinks `files/` at a scratch volume
  would otherwise find the link replaced by a plain directory. Measured
  2026-12-01: `remove_all` on a symlink-to-directory unlinks the link (returns 1)
  and leaves the target, so that failure is silent.
- **One failure is swallowed, and the reason is written down.**
  `Cache::ensure_format_version()` ignores a `vacuum()` that could not run: the
  store is correct without the reclaim, and a `Cache` that refused to construct
  over a file-size optimization would stop the server for something that changes
  no answer. It is the only empty `catch` in `src/`; every other failure
  propagates to the boundary, where `Server` decides what it is worth.
- **`Server` owns the policy at the boundary.** A failed cache *read* is logged
  and treated as a miss — the page is one network round trip away. A failed cache
  *write* is logged and the parsed content is served anyway: the request
  succeeded, and the cache is best-effort. Each has its own `try`, so a storage
  fault can never be mislabelled as a parser error.

Deleted as unused: `SqliteDb::checkpoint()` (no caller anywhere, including
tests), `SqliteDb::remove()`, `Cache::remove()`, `Cache::evict_expired()`,
`Cache::size_bytes()`, `Cache::row_count()` (none had a production caller;
`Cache::put()` reaches the store's own size and count queries directly). The
equivalent behaviour is still covered at the layer where it lives —
`SqliteDbTest.EvictExpiredDropsStaleRows` and `RowCountAndSizeReflectStoredRows`.

## Signals

`Server::run()` installs `shutdown_handler` for SIGINT and SIGTERM. The handler
claims the pointer with `g_http_server.exchange(nullptr)`, so exactly one signal
can ever reach `stop()`; the global is `std::atomic<httplib::Server*>` because a
plain pointer would be a data race against the thread that publishes it.

The handler is sound for the pinned cpp-httplib v0.16.0, which was checked
against the fetched header rather than assumed. `Server::stop()` reads
`is_running_` (`std::atomic<bool>`), exchanges `svr_sock_`
(`std::atomic<socket_t>`, and `socket_t` is `int`, so both are always lock-free
on this toolchain), then calls `shutdown(2)` and `close(2)`. **No mutex is taken
anywhere on that path.** Those two syscalls are in the POSIX async-signal-safe
table and lock-free atomic operations are permitted in a handler, so there is no
deadlock hazard to engineer around. `sigwait()` on one dedicated thread stays
the textbook shape (C++ Core Guidelines CP.201), but here it would be hardening,
not a defect fix.

Residual, Debug-only: `stop()` contains
`assert(svr_sock_ != INVALID_SOCKET)`, whose failure path writes to stderr.
Release builds define `NDEBUG` and compile it out, and the one-shot exchange
above removes the second call that would be needed to reach it. Three
double-signal trials against the Debug binary (SIGINT alone; SIGINT then
SIGTERM; SIGINT twice) all exited 0 with no assertion.

Correction, 2026-11-28: an earlier revision of this section — and the matching
code comment — claimed `stop()` takes a mutex, so a signal could deadlock the
shutdown, and listed `sigwait()` as the queued fix for that defect. Reading
v0.16.0 showed the claim was false. The data race on `g_http_server` was real
and is fixed; the async-signal-safety defect was not.

## Rate Limit Handling

- Detect HTTP 429/503 (and 522) from cppreference.com
- `search()` backs off exponentially (`rate_limit_retry_delay_ms * 2^attempt`);
  the page fetches retry at a flat delay. Both stop at `max_retries` attempts.
- `client::RetryBudget` bounds one call to `request_budget_timeouts` × client
  timeout, counting the backoff about to be slept plus the full timeout of the
  attempt that follows it. A loop whose next sleep would cross that deadline
  returns its failure instead of sleeping, so a retry never outlives the
  caller's wait (`caller_wait_timeouts`, one timeout longer).
- Cache hit → serve from cache (respects TTL), no HTTP call

## Tooling

- **Comments use American English.** `initialize`, `serialize`, `normalize`,
  `behavior` - not `initialis`, `serialis`, `normalis`, `behaviour`. Applies to
  `//` and block comments in every `.cpp`, `.hpp`, `.cppm` under `src/` and
  `tests/`.
- Identifiers and wire strings are not comments, so the rule does not apply.
  Two live examples keep their spelling: the test name
  `CacheTest.ConcurrentReadersAndWriterSerialise`, and
  `"notifications/cancelled"`, a JSON-RPC method named by the MCP spec.
  Renaming that one breaks the protocol, not the style.
- C++23 required (`#error` guard in source)
- Dependencies use `FetchContent_MakeAvailable()` only; the deprecated
  `FetchContent_Populate()` (policy `CMP0169`) is not called anywhere
- clangd LSP configured via `opencode.json` with `--clang-tidy`
- `compile_commands.json` at the repo root is a symlink to
  `cmake-build-debug/compile_commands.json`, so clangd and clang-tidy find the
  database CMake generates instead of an old copy. It must stay untracked: a
  committed copy goes stale and points the IDE at another project's compiler.
- clangd reports two `no matching function for call to 'fail'` errors in
  `src/db/db_impl.cpp` that nothing else does. Measured 2026-11-30:
  `clang++ -fsyntax-only` with the file's own compile command is clean, clang-tidy
  is clean, a translation unit outside any module with the identical
  `std::format(...)` → `std::string_view` call is clean under the same clangd,
  spelling `std::string_view{...}` explicitly fails the same way rather than
  fixing it, and regenerating the module's `.pcm` files does not change it. It is
  a clangd limitation in module mode on that one conversion, not a defect in the
  file, which is why the workaround tried earlier was reverted.
- Build artifacts live in `out/<Debug|Release>/` (gitignored)
