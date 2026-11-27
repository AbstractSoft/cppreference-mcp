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
├── main.cpp                  — entry point, config path resolution
├── client/                   — cppreference.com HTTP client
│   ├── search()              — HTML search → regex extract /cpp/ links
│   ├── get_page_content()    — MediaWiki JSON API (unused)
│   └── get_page_html()       — direct HTML fetch for parser
├── server/                   — MCP JSON-RPC 2.0 server (2026-07-28)
│   ├── protocol.cpp/hpp      — request validation and method dispatch
│   ├── server.cpp/hpp        — stdio/HTTP transports, tool execution
│   ├── discover_result()     — capabilities and supported versions
│   ├── list_tools_result()   — advertise cppreference-lookup tool
│   └── handle_tools_call_sync() — search → cache → fetch → parse
├── parser/                   — HTML → markdown converter
│   ├── html_to_md.cpp/hpp    — convert_html_to_markdown()
│   │   — fix_urls(), fix_cpp_spacing(), noise filtering
├── config/                   — JSON config file loader
├── cache/                    — TTL-based SQLite cache wrapper
│   ├── get()                 — mutex-locked, evict_expired every 50 calls
│   ├── put()                 — eviction before insert, size-based
│   └── evict_expired()       — periodic TTL cleanup
├── db/                       — SQLite database layer (WAL mode)
│   ├── get()                 — filtered by expires_at > now
│   ├── put()                 — INSERT OR REPLACE with TTL
│   ├── evict_oldest()        — DELETE oldest rows by expires_at
│   ├── evict_expired()       — DELETE WHERE expires_at <= now
│   ├── checkpoint()          — PASSIVE WAL checkpoint
│   └── row_count()           — SELECT COUNT(*)
└── thread_pool/              — Async task queue (future-based)
    ├── submit()              — template method, returns std::future
    ├── wait_all()            — blocks until all tasks complete
    └── wait_all_with_timeout() — waits with deadline
```

Namespaces match folder structure: `cppreference::client`,
`cppreference::server`, etc.

## MCP Protocol

Targets revision `2026-07-28` only. The legacy `initialize` handshake is
gone.

- Every request carries `params._meta` with
  `io.modelcontextprotocol/protocolVersion`,
  `io.modelcontextprotocol/clientInfo`, and
  `io.modelcontextprotocol/clientCapabilities`.
- Methods: `server/discover`, `tools/list`, `tools/call`. `initialize`
  returns `-32601` (method not found).
- Results carry `resultType`; discover and list results also carry
  `ttlMs` and `cacheScope`.
- Streamable HTTP requires `Accept: application/json, text/event-stream`
  and mirrors body fields into `MCP-Protocol-Version`, `Mcp-Method`, and
  `Mcp-Name` (for `tools/call`).
- Header mismatches return `-32020`; unsupported versions return
  `-32022`.

## Threading

- **HTTP client**: `std::mutex` protects the shared `httplib::Client`
  during `Get()` calls. The client is a `unique_ptr` created once in the
  constructor.
- **Cache**: `std::mutex` serializes all
  `get`/`put`/`remove`/`evict_expired`/`size_bytes`/`row_count` calls.
  `get_call_count_` is `std::atomic`.
- **Server logging**: `static std::mutex log_mutex_` prevents interleaved
  output from concurrent thread pool workers.
- **Thread pool**: Worker threads process `handle_tools_call_sync` tasks
  with a configurable timeout (5× client timeout).
- **SQLite**: Opened with `SQLITE_OPEN_NOMUTEX` — all access must be
  synchronized by the caller (enforced via the `Cache` mutex).
- **html_md parser**: Thread-safe — concurrent `convert()` calls on the
  same `Converter` instance use per-call stack state (no mutable members).

## Parser Design

### Public API

- `convert_html_to_markdown(const std::string& html) → std::string` —
  single entry point, processes HTML → markdown.

### html_md Library (FetchContent)

- Fetched from `https://github.com/AbstractSoft/html_md.git` via CMake
  FetchContent.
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
- Meson-based project — CMake wrapper generated at configure time to
  build as a static library.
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

- **Before insert**: size check and eviction happen before `put()` to
  prevent exceeding `max_size_mb`.
- **Row-count-based**: `to_evict = (overage * 11) / (avg_row_size * 10)`
  — estimates average row size from current total size / row count,
  evicts enough rows to cover the overage with 10% headroom.
- **TTL expiration**: `evict_expired()` is called automatically every 50
  `get()` calls via an atomic counter.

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
- `gumbo-parser` 0.13.2 (HTML5 parser, Apache 2.0) — fetched by html_md

System:

- SQLite3
- OpenSSL (required by cpp-httplib)

## Configuration

`config.json` is copied to the output directory alongside the binary on
every build. Required sections: `cache`, `client`, `content`, `server`.
All validated at startup.

A `config.json` in the working directory takes precedence; otherwise the
copy next to the executable is used.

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

- `http_port` > 0 → HTTP server mode (JSON-RPC over POST `/`); 0 → stdio
  mode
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

## Rate Limit Handling

- Detect HTTP 429/503 from cppreference.com
- Retry after `rate_limit_retry_delay_ms` (up to `max_retries` attempts)
- Cache hit → serve from cache (respects TTL), no HTTP call

## Tooling

- C++23 required (`#error` guard in source)
- clangd LSP configured via `opencode.json` with `--clang-tidy`
- `compile_commands.json` present (generated by CMake)
- Build artifacts live in `out/<Debug|Release>/` (gitignored)
