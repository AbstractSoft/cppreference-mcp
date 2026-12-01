# cppreference-mcp

An MCP server that answers a C++ question with the cppreference.com page for it,
converted to markdown. One tool, one argument: ask for `std::span` or `noexcept`
and the reply is the documentation a human would have read, in a form an agent can
use — code blocks fenced, tables actually tables, navigation and language
switchers gone.

It speaks the 2026-07-28 MCP protocol statelessly and the three 2025 revisions
through the classic `initialize` handshake, so one binary serves a client that has
negotiated the modern era and one that has not. A local SQLite cache sits in front
of the site: an uncached topic costs one upstream request, a cached one costs
none.

## How a lookup runs

1. **Search.** The query goes to the site's HTML search page rather than the
   MediaWiki JSON API, which mishandles `::`. Template arguments are stripped
   first, so `std::shared_ptr<int>` searches as `std::shared_ptr`. A term that
   names one page uniquely gets a redirect, and that redirect *is* the answer:
   the search client does not follow it, because the article it points at opens
   with the site's own navigation links. Following them once served
   `std::ranges::sort` as "C++ compiler support" — a real page, with `isError`
   false, and nothing to hint at the mistake.
2. **Fetch.** The rendered HTML of that page is fetched with a browser
   User-Agent. A 429, 503 or 522 from the site is retried with backoff, inside a
   per-call budget.
3. **Convert.** gumbo parses the HTML, html_md renders markdown, and a chain of
   validity passes repairs what those two leave behind: code fences, tables,
   description lists, in-page anchors, escaped LaTeX, heading levels, noise
   sections.
4. **Cache.** The converted markdown is stored under `page:<title>` with a TTL.
   The store records which converter wrote it, so rows from an older build are
   cleared on start rather than served as current.
5. **Answer.** The markdown arrives as one `text` content block. A query that
   resolves to no page returns `isError` naming the query that failed — never a
   guess from a hand-written list of topic names.

## The tool

| Field | Value |
| --- | --- |
| Name | `cppreference-lookup` |
| Title | C++ Reference Lookup |
| Input | `{"query": "C++ symbol or keyword"}` — required, no extra properties |
| Output | one `text` content block holding the page as markdown |
| On no match | `isError: true`, with the query that could not be resolved |

## Requirements

- macOS or Linux, and **upstream LLVM, not Apple clang**. The configuration
  dependency is built on named C++ modules, and a consumer must compile them with
  the toolchain that produced them. `brew install llvm` is enough; the build
  selects it and prints which compiler it chose.
- CMake 3.30 or newer, and Ninja.
- SQLite3 and OpenSSL.
- git, for the six dependencies CMake fetches at configure time: nlohmann/json,
  cpp-httplib, thread_pool, configuration, html_md, gumbo-parser. GoogleTest is
  fetched too, but only with `-DBUILD_TESTS=ON`.

## Build

```bash
cmake -S . -B cmake-build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build cmake-build-debug
```

`-G Ninja` is not a preference. With no cache to read, CMake takes its default
generator — Unix Makefiles on macOS — and Makefiles cannot build named modules.
A Release build takes the same two lines with `cmake-build-release` and
`-DCMAKE_BUILD_TYPE=Release`.

The binary lands in `out/Debug/` (or `out/Release/`) next to the `config.json` the
build copies there, and finds its shared dependency through the build-tree rpath:

```bash
./out/Debug/cppreference-mcp
```

`SIGINT` or `SIGTERM` stops the listener and exits. The transport is HTTP only;
there is no stdio mode.

## Configure

`config.json` is read from **beside the executable** and nowhere else. A working
directory is not a configuration decision, so the same binary behaves the same
however it is launched.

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

Every section and every key is optional; what is absent keeps its default, and
what is present is validated at startup. A file that does not parse is fatal —
someone meant to configure the process. A file that is simply missing prints a
warning naming the path it looked at, and the server starts on the defaults.

| Key | Default | Accepted range |
| --- | --- | --- |
| `cache.enabled` | `true` | — |
| `cache.path` | `./cache.db` | — |
| `cache.default_ttl_seconds` | `300` | 1 – 86400 |
| `cache.max_size_mb` | `50` | 1 – 1024 |
| `client.base_url` | `https://en.cppreference.com` | — |
| `client.timeout_seconds` | `10` | 1 – 3600 |
| `client.rate_limit_retry_delay_ms` | `1000` | 1 – 60000 |
| `client.max_retries` | `3` | 1 – 10 |
| `content.dump_files` | `false` | — |
| `server.thread_pool_size` | `10` | 1 – 256 |
| `server.http_port` | `8082` | 1024 – 65535 |

A relative path in the file — `cache.path`, and the `files/` directory
`dump_files` writes to — resolves against the executable's directory, never the
working directory. An absolute path is taken as written.

## Point a client at it

The endpoint is `POST /` on the configured port:

```json
{
  "mcpServers": {
    "cppreference": { "type": "http", "url": "http://127.0.0.1:8082/" }
  }
}
```

Clients that open with `initialize` get the legacy era and need nothing else. A
client can be set to the 2026-07-28 revision (in OpenCode, `protocol: "auto"` or
`"2026-07-28"`) and then discovers the server with `server/discover` instead.

To drive it by hand, a legacy-era call:

```bash
curl -s -X POST http://127.0.0.1:8082/ \
  -H 'Accept: application/json, text/event-stream' \
  -H 'Content-Type: application/json' \
  --data '{"jsonrpc":"2.0","id":1,"method":"tools/call",
    "params":{"name":"cppreference-lookup","arguments":{"query":"std::span"}}}'
```

and the same call under the modern era, where the revision, the client identity
and its capabilities travel in `params._meta`. Streamable HTTP also mirrors those
body fields into request headers, and a missing or mismatched one is `-32020`,
which is why all three are present:

```bash
curl -s -X POST http://127.0.0.1:8082/ \
  -H 'Accept: application/json, text/event-stream' \
  -H 'Content-Type: application/json' \
  -H 'MCP-Protocol-Version: 2026-07-28' \
  -H 'Mcp-Method: tools/call' \
  -H 'Mcp-Name: cppreference-lookup' \
  --data '{"jsonrpc":"2.0","id":1,"method":"tools/call",
    "params":{"name":"cppreference-lookup","arguments":{"query":"std::span"},
      "_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28",
        "io.modelcontextprotocol/clientInfo":{"name":"curl","version":"8"},
        "io.modelcontextprotocol/clientCapabilities":{}}}}'
```

## Protocol

The era is chosen per request: `params._meta` carrying
`io.modelcontextprotocol/protocolVersion` means modern, anything else means the
legacy handshake.

| | Modern | Legacy |
| --- | --- | --- |
| Revisions | `2026-07-28` | `2025-11-25`, `2025-06-18`, `2025-03-26` |

**Modern era.**

- Methods: `server/discover`, `tools/list`, `tools/call`, `ping`.
- `initialize` has no place in a stateless protocol: it answers `-32601`, and
  `server/discover` is the call to make instead.
- Results carry `resultType`; discover and list results also carry `ttlMs` and
  `cacheScope`.
- Streamable HTTP requires `Accept: application/json, text/event-stream` and
  mirrors body fields into `MCP-Protocol-Version`, `Mcp-Method` and `Mcp-Name`
  (the last for `tools/call`). A mismatch is `-32020`.
- An unsupported revision is `-32022`, whose `data.supported` lists the modern and
  legacy revisions so a client can fall back. Version support is checked before
  header mirroring, so an old revision reaches `-32022` even when the mirrored
  headers are absent.
- Statuses are strict: `-32601` maps to 404, parameter and header errors to 400.

**Legacy era.**

- Methods: `initialize` first, then `tools/list` and `tools/call`. The handshake
  echoes the requested revision or answers with the newest it speaks.
- Modern-only fields (`resultType`, `ttlMs`, `cacheScope`, `_meta`) are stripped
  from results.
- No `Mcp-Session-Id` is issued; sessions are optional in those revisions.
- Header mirroring is not enforced.
- Errors answer 200 so a client that reads only the body still sees the JSON-RPC
  error. Framing errors (`-32700`, `-32600`) are settled before the era is read,
  so they answer 400 in both.

Before any body is buffered, the transport applies its own rules:

| Condition | Status |
| --- | --- |
| Method is not `POST` | 405 |
| `Accept` inadequate, as defined below | 406 |
| `Content-Type` is not `application/json` | 400 |
| `Content-Length` missing (chunked or length-less body) | 411 |
| Body larger than 1 MiB | 413 |

Inadequate `Accept` means the header lists neither `application/json` nor
`text/event-stream`, and is not `*/*`. A chunked body is refused because
cpp-httplib bounds only a body whose length it knows before reading.

Every one of those is a JSON-RPC error object under `-32600`, never a bare text
body, because a client that parses the answer should not have to parse two
formats.

## Cache

SQLite, one table: `key`, `content`, `expires_at`.

- **Before insert**, expired rows go and the store is brought under
  `max_size_mb`, so the limit applies to the state the new row lands in.
- **Counted once, not looped.** The eviction count is derived from bytes, because
  the size signal is the logical database size and a `DELETE` does not lower it.
- **TTL expiry** also runs every 50 reads, so a store nobody writes to still ages.
- **The store is versioned.** It holds converter output rather than pages, so a
  row written by an older build is not old data — it is output this build would
  no longer produce, and a client cannot tell. `meta.converter_format_version`
  names what wrote the rows; on a mismatch, or when nothing was ever recorded, the
  rows are cleared, reclaimed with one `VACUUM`, and the start says so in the log.
- **Absence is not failure.** A missing or expired key answers "miss"; only an
  operation that could not run throws. A broken store is logged and treated as a
  miss, and a failed write is logged while the parsed page is served anyway: the
  cache is best-effort, and the request succeeded.

To reset it, stop the server and delete `cache.db` beside the executable.

## The markdown you get back

The converters this project uses are third-party, and two of their defects reach
every page: a code block is fenced with one backtick rather than three, and a
`<tbody>` table is written without the delimiter row that makes it a table.
Rather than patch a fetched dependency, the parser repairs the output in passes
that are each unit-tested: fences are rebuilt and tagged `cpp`, tables are
reconstructed as GitHub markdown with `<br>`-joined cells and escaped bars,
description lists are rejoined, in-page anchors are rewritten to the headings that
actually exist, and a heading the extractor swallowed into a table row is broken
back out so the section outline stays intact.

Set `content.dump_files` to `true` to see it. Every page the server answers is
written to `files/` beside the executable as `<title>.md`, plus `<title>.html`
when the page was fetched. The directory describes one run: it is emptied at
startup, and it is linted rather than committed.

```bash
markdownlint --config .markdownlint.dumps.json 'out/Debug/files/*.md' 2>&1
```

## Rate limits

cppreference.com rate-limits, so the design tries to make one request per uncached
topic and never spend a second one. Searches back off exponentially
(`rate_limit_retry_delay_ms * 2^attempt`), page fetches retry at a flat delay, both
stop at `max_retries`, and `RetryBudget` bounds the whole call so a retry loop
never outlives the caller's wait. A cache hit asks the site for nothing.

## Development

```bash
cmake -S . -B cmake-build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTS=ON
cmake --build cmake-build-debug || exit 1
ctest --test-dir cmake-build-debug --output-on-failure
```

306 tests across the parser, the protocol and both eras, transport admission, the
cache and store round-trips, retry budgets, configuration validation, and an
integration suite that starts the real server on a loopback port and drives it
with JSON-RPC over a socket against a mock cppreference.com in the same process.
That is what proves a second lookup was a cache hit and that a failed search
fetched no page behind it.

Extras, all switches on the same Debug directory:

```bash
-DENABLE_SANITIZERS=ON   # ASan + UBSan; run with ASAN_OPTIONS=detect_leaks=1
-DENABLE_COVERAGE=ON     # instrumented libraries; report with llvm-cov
-DENABLE_FUZZING=ON      # libFuzzer target for the converter (Debug + Clang only)
```

The fuzz target runs as its own ctest case; a ten-minute hunt over the seed corpus
and real page dumps is the actual search. The `module_firewall` case imports every
module with no include directories at all and uses them, so a third-party type in
an interface fails the build rather than the review.

`AGENTS.md` carries the internals: the module rules, the threading and lifetime
decisions, the toolchain traps measured the hard way, and the build gates.

## Layout

```text
src/
├── main.cpp      loads the configuration, starts the listener
├── client/       cppreference.client — search and page fetch, retry budget
├── server/       protocol (dual-era MCP), transport, HTTP policy, the listener
├── parser/       cppreference.parser — HTML to markdown, and the validity passes
├── config/       cppreference.config — sections, defaults, validation
├── cache/        cppreference.cache — best-effort document cache
└── db/           cppreference.db — SQLite handle, one table per concern
```

Every layer is a named module except the JSON seam inside `server/`, and no
third-party type crosses an interface.

## License

Apache License 2.0. See the header of any source file.

Copyright (C) 2026 Eduard Ghergu, PhD <eduard.ghergu@professional-programmer.com>
