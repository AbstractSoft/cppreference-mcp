# cppreference-mcp

## Build

```bash
cmake -S . -B cmake-build-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build cmake-build-debug
```

Release: replace `cmake-build-debug` with `cmake-build-release`.

Run: `out/Debug/cppreference-mcp` (binary + `config.json` copied alongside).

## Tests

```bash
cmake -S . -B cmake-build-debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON
cmake --build cmake-build-debug
ctest --test-dir cmake-build-debug --output-on-failure
```

Suites: `ParserTest` (markdown conversion), `ProtocolTest` + `EraTest` +
`HttpStatus` + `VersionLists` (MCP protocol), `HttpPolicy`/`HttpTransport`
(transport admission and status wiring), `Cache`/`SqliteDb` (storage
round-trips), `RetryBudget` (retry deadlines), `ConfigTest`/`ConfigTypes`
(validation).

Fuzz target for the request boundary (`tests/fuzz_protocol.cpp`):

```bash
cmake -S . -B cmake-build-fuzz -G Ninja -DBUILD_FUZZ_TARGETS=ON \
    -DCMAKE_C_COMPILER=/opt/homebrew/opt/llvm/bin/clang \
    -DCMAKE_CXX_COMPILER=/opt/homebrew/opt/llvm/bin/clang++
cmake --build cmake-build-fuzz --target cppreference-mcp-fuzz-protocol
./out/Debug/cppreference-mcp-fuzz-protocol -max_total_time=90 tests/fuzz_corpus
```

AppleClang has the `fuzzer/FuzzedDataProvider.h` header but not the
`libclang_rt.fuzzer_osx.a` runtime, so the fuzz target must be configured
with Homebrew LLVM clang. Plain `clang-tidy` from the CLion toolchain also
fails to find its builtin headers here; use `/opt/homebrew/opt/llvm/bin/clang-tidy`.

Coverage (Clang):

```bash
cmake -S . -B cmake-build-debug -DBUILD_TESTS=ON -DENABLE_COVERAGE=ON
cmake --build cmake-build-debug --target cppreference-mcp-tests
cd out/Debug
LLVM_PROFILE_FILE=cppreference.profraw ./cppreference-mcp-tests
xcrun llvm-profdata merge -sparse cppreference.profraw \
    -o cppreference.profdata
xcrun llvm-cov report ./cppreference-mcp-tests \
    -instr-profile=cppreference.profdata \
    ../../src/server/protocol.cpp ../../src/parser/html_to_md.cpp
```

## Architecture

```text
src/
├── main.cpp                  — entry point, config path resolution, defaults-only
│                               fallback when no config.json exists
├── client/
│   ├── client.cpp/hpp        — cppreference.com HTTP client
│   │                          search(), get_page_html(), get_page_content() (unused)
│   └── retry_budget.hpp       — RetryBudget, request_budget_timeouts,
│                                caller_wait_timeouts, fits_before_deadline()
├── server/
│   ├── protocol.cpp/hpp      — dual-era MCP dispatch and validation
│   ├── era.hpp               — Era: Modern | Legacy | Unknown
│   ├── request_context.hpp   — RequestContext: mirrored streamable-HTTP headers
│   ├── protocol_response.hpp — ProtocolResponse: body + the era it was served under
│   ├── http_policy.hpp       — transport admission rules (free functions only)
│   ├── http_request_headers.hpp — RequestHeaders: what the rules inspect
│   ├── http_verdict.hpp      — Verdict + the statuses/JSON-RPC code it can carry
│   ├── http_transport.cpp/hpp — one JSON-RPC request over HTTP, status by era
│   ├── server.cpp/hpp        — listener, tool execution, cache and parser wiring
│   └── (protocol.hpp also holds the protocol constants: tool_name,
│       mcp_protocol_version, legacy_protocol_versions, meta_* keys, error_* codes)
├── parser/
│   ├── html_to_md.cpp/hpp    — convert_html_to_markdown(): fix_urls(),
│   │                          fix_mathjax(), fix_cpp_spacing(), noise filtering
│   └── section.hpp           — Section: one markdown section and its noise flag
├── config/
│   ├── config.cpp/hpp        — load, seed defaults, validate; Config, and the
│   │                          defaults table + apply_defaults()/apply_ranges()
│   ├── cache_config.hpp      — CacheConfig
│   ├── client_config.hpp     — ClientConfig
│   ├── content_config.hpp    — ContentConfig
│   ├── server_config.hpp     — ServerConfig
│   ├── application_config.hpp — ApplicationConfig: the four sections
│   ├── defaults_only.hpp     — DefaultsOnly tag type
│   └── numeric_setting.hpp   — NumericSetting: key + default + range, one record
├── cache/
│   └── cache.cpp/hpp         — TTL cache wrapper: get() query, put() command
└── db/
    ├── sqlite_db.cpp/hpp     — WAL SQLite handle; queries get/size_bytes/row_count,
    │                          commands put/evict_expired/evict_oldest
    ├── sqlite_error.hpp      — SqliteError: operation, sqlite code, sqlite3 text
    └── statement_guard.hpp   — detail::StatementGuard: reset and unbind on exit
```

One struct or class per header, named for the type. Types that used to share a
header with their users (`Era`, `RequestContext`, `ProtocolResponse`, `Verdict`,
`RequestHeaders`, the five config sections, `Section`, `SqliteError`,
`StatementGuard`, `RetryBudget`) are now their own files, each of which compiles
on its own.

Three deliberate exceptions: `Preparation` stays a local struct inside
`SqliteDb::init()`, because nothing outside that function can name it;
`ToolCallHandler` is a `using` alias for the callback `Protocol`'s constructor
takes, so it stays in `protocol.hpp`; and `protocol.hpp` keeps the protocol
constants (versions, `_meta` keys, error codes) beside `Protocol`, since they are
values rather than types.

Namespaces match folder structure: `cppreference::client`,
`cppreference::server`, etc.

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

- **HTTP client**: `std::mutex` protects the shared `httplib::Client`
  during `Get()` calls. The client is a `unique_ptr` created once in the
  constructor.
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
- Built as `libhtml_md.a` static library, linked to cppreference-mcp.

### gumbo-parser (FetchContent)

- Fetched from `https://codeberg.org/gumbo-parser/gumbo-parser.git`
  v0.13.2 via FetchContent.
- C99 HTML5 parser, Apache 2.0.
- Meson-based project with no `CMakeLists.txt`, so
  `FetchContent_MakeAvailable()` only downloads it; the root CMakeLists
  globs `src/*.c` into a `gumbo` static library (`C_STANDARD 99`).
- Handles HTML5 parsing with proper DOM tree construction.

### Post-Processing (html_to_md.cpp)

- `fix_urls()` — rewrites `(/` relative URLs to full
  `https://www.cppreference.com` URLs.
- `fix_cpp_spacing()` — inserts spaces after C++ keywords (`template`,
  `class`, `namespace`, `using`, `typedef`) when followed immediately by
  an alpha character.
- Noise filtering: removes navigation headings, tool links, view links,
  action links, variant links, search links, "In other languages",
  categories, edit links, nav list items, and navigation table rows.
- Section extraction: finds the first useful `###` section (Template
  parameters) through the last useful section.
- **Section trimming**: analyzes markdown from the end, identifies noise
  sections (See also, External links, References, Categories, Navigation,
  Tools, etc.) versus relevant sections (Example, Defect reports, Notes,
  Member functions, etc.), and removes trailing noise sections.
- Blank line normalization: collapses 3+ consecutive blank lines to 2.

### Key Design Decisions

### Search Strategy

- Uses the HTML search page (`/index.php?title=Special:Search`) instead
  of the broken MediaWiki JSON search API (which fails on `::` queries).
- Regex extracts `/cpp/...` hrefs from search results.
- Returns the first `cpp/` path (e.g., `cpp/container/vector`).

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
  `size_bytes()` is the file and `DELETE` does not shrink a file, an exhausted
  table left it spinning forever without reclaiming anything.
- **Empty-but-large store**: if `rows == 0` the pass returns. Pages that are
  free but still allocated to the file are a `VACUUM` question, not one to make
  mid-request.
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
- `AbstractSoft/thread_pool` (async task queue)
- `AbstractSoft/configuration` (JSON config loading, header-only)
- `AbstractSoft/html_md` (HTML-to-markdown converter, Apache 2.0)
- `gumbo-parser` 0.13.2 (HTML5 parser, Apache 2.0) — fetched directly,
  not through html_md's own declaration

System:

- SQLite3
- OpenSSL (required by cpp-httplib)

## Configuration

`config.json` is copied to the output directory alongside the binary on
every build. Sections and keys are both optional: `cache`, `client`,
`content` and `server` all fall back to their defaults, and so does any
single key inside them. Everything that is present is validated at
startup.

A `config.json` in the working directory takes precedence; otherwise the
copy next to the executable is used. If neither exists, `main` builds the
configuration through `Config(DefaultsOnly)` and warns on stderr: every
section and key comes from the defaults, which is exactly what an empty
document yields, and the server starts. A file that exists but does not
parse is still fatal — the operator meant to configure the process. A path
handed to `Config` explicitly must exist too; only the *searched* default
location falls back.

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

- Default values live in `config.cpp`, not on the `*Config` structs in
  `config.hpp`. Each validated numeric setting is one row of
  `numeric_settings` — key path, default, lower bound, upper bound — and the
  four defaults nothing validates sit in the block below it. Seeding
  (`apply_defaults()`) and bounds checking (`apply_ranges()`) both loop over
  that table, so a value, its range and its error text cannot drift apart and
  adding a setting is one row plus one struct field.
- `apply_defaults()` writes the defaults into the loaded document for any key
  the file left out (`set_if_absent()`), and only then does the reflectable
  read run: the file wins wherever it speaks and the struct fields never stand
  in for a default. This is not decoration — `Reflectable::from_json` leaves
  an absent key at whatever the object already holds, so without the seeding an
  omitted key would fall back to zero or empty.
- `every_default_within_its_range()` is a `consteval` walk of the table behind
  a `static_assert`: a default outside its own bounds is a build error, not a
  startup failure no config file could write away.
- Every validated value must be positive; the bounds are `size_t` and each
  field has a lower and an upper limit (`config.cpp`, `require_range()`):
  `default_ttl_seconds` 1..86400, `max_size_mb` 1..1024,
  `timeout_seconds` 1..3600, `rate_limit_retry_delay_ms` 1..60000,
  `max_retries` 1..10, `thread_pool_size` 1..256, `http_port` 1024..65535.
  The floor of 1 means retries cannot be disabled from configuration.
- An upper bound is mandatory on every `size_t` field: nlohmann turns a
  negative JSON number into a huge unsigned value instead of rejecting it,
  so a lower-bound-only check would accept it.
- `http_port` carries JSON-RPC over POST `/` and must be 1024..65535. The
  stdio transport has been removed: port 0, which used to select it, is
  rejected, and `Server::run()` is HTTP-only.
- `dump_files` → saves parsed `.md` and raw `.html` to the `files/`
  directory

## SQLite Schema

```sql
CREATE TABLE IF NOT EXISTS cache (
    key TEXT PRIMARY KEY,
    content TEXT NOT NULL,
    expires_at INTEGER NOT NULL
);
```

- `key`: `page:<title>` (e.g., `page:cpp/container/vector`)
- `content`: Parsed markdown
- `expires_at`: Unix timestamp (seconds)

### Handle lifecycle

Two rules keep the SQLite layer honest, both of them learned the hard way:

- **Read a column before `sqlite3_reset`.** The pointer `sqlite3_column_text`
  returns is only valid until the statement is reset. Resetting first makes
  every read return nothing: `get()` always missed and eviction never saw the
  cache grow. `read_counter()` and the statement guard exist so no call has to
  remember the order.
- **A throw from `init()` releases what it opened.** A constructor that throws
  never runs its destructor, and `sqlite3_open_v2` can hand back an allocated
  handle even while reporting failure. Without the release, each failed
  constructor leaked roughly 170 KB: 5 000 failures reached 850 MB of resident
  memory, and LeakSanitizer counted 36.7 MB of indirect leakage in 300 objects.
  With it, the loop is flat at 3 MB and the sanitizer is silent.

### Command Query Separation

`SqliteDb` and `Cache` are split by whether they answer or act, and the split is
visible in the signatures rather than in a comment:

- **Queries** return a value and change nothing: `get()` →
  `std::optional<std::string>`, `size_bytes()` and `row_count()` → `size_t`.
- **Commands** act and return nothing: `put()`, `evict_expired()`,
  `evict_oldest()`, `Cache::put()` are all `void`.
- **Failure is an exception**, `db::SqliteError`, carrying the operation name, the
  sqlite3 result code and sqlite3's own message. Nothing returns `bool` any more,
  so there is no return value to drop on the floor — which is precisely how the
  `get()` reset-before-read bug survived: every caller was content that nothing
  crashed.
- **Absence is not failure.** A key that is missing or expired answers
  `std::nullopt`; only an operation that could not run throws. Conflating them
  would make the server unable to tell a cache miss from a broken store, and it
  would turn every miss into an exception on a path that runs for all traffic.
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

- C++23 required (`#error` guard in source)
- Dependencies use `FetchContent_MakeAvailable()` only; the deprecated
  `FetchContent_Populate()` (policy `CMP0169`) is not called anywhere
- clangd LSP configured via `opencode.json` with `--clang-tidy`
- `compile_commands.json` present (generated by CMake)
- Build artifacts live in `out/<Debug|Release>/` (gitignored)
