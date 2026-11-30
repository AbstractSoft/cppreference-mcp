/*
 * cppreference MCP server
 *
 * Copyright (C) 2026 Eduard Ghergu, PhD <eduard.ghergu@professional-programmer.com>
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// The firewall check for the project's modules.
//
// This target is linked against cppreference.db, cppreference.parser and
// cppreference.protocol and given no include directory of any kind — not src/, not
// sqlite3.h, not converter.hpp, not httplib.h. If a third-party type reappears in
// any of those interfaces, this file stops compiling, which is the outcome we want
// to see here rather than in a consumer that has no idea what it imported.
//
// It also runs, because an interface that compiles but cannot do anything is not
// much of a module: a row goes in and comes back out, a page converts, and the two
// channels the storage layer promises — a result for absence, an exception for
// failure — are both checked from a translation unit that cannot see sqlite at all.

import cppreference.cache;
import cppreference.client;
import cppreference.config;
import cppreference.db;
import cppreference.parser;
import cppreference.protocol;

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>

namespace
{
    namespace cache = cppreference::cache;
    namespace client = cppreference::client;
    namespace config = cppreference::config;
    namespace db = cppreference::db;
    namespace parser = cppreference::parser;
    namespace server = cppreference::server;
    namespace http_policy = cppreference::server::http_policy;

    int failures = 0;

    void expect(const bool condition, const char* what)
    {
        if (!condition)
        {
            ++failures;
            std::cerr << "FAIL: " << what << '\n';
        }
    }

    // std::filesystem::unique_path() is not implemented in Apple libc++, so the
    // name comes from a process-local counter, as in the test suite.
    std::filesystem::path temp_db_path(const std::string& tag)
    {
        static std::atomic<int> counter{0};
        return std::filesystem::temp_directory_path() /
            ("cppreference-mcp-firewall-" + tag + "-" + std::to_string(counter++) + ".db");
    }
} // namespace

int main()
{
    const auto path = temp_db_path("store");
    std::filesystem::remove(path);

    {
        const db::SqliteDb store{path.string()};

        // Absence is a result, not a failure: nullopt, no exception.
        expect(store.get("absent") == std::nullopt, "a missing key answers nullopt");
        expect(store.row_count() == 0, "a fresh store holds no rows");

        store.put("page:cpp/vector", "<html>vector</html>", 3600);

        const auto found = store.get("page:cpp/vector");
        expect(found.has_value(), "the row that was written is readable");
        expect(found.value_or("") == "<html>vector</html>", "the row reads back unchanged");
        expect(store.row_count() == 1, "one row is stored");
        expect(store.size_bytes() > 0, "the store reports a size");

        // A row whose lifetime has already passed reads as absent, and the sweep
        // command reclaims it. Neither answer arrives as a bool.
        store.put("page:cpp/spans", "<html>spans</html>", 0);
        expect(store.get("page:cpp/spans") == std::nullopt, "an expired row reads as absent");

        store.evict_expired();
        expect(store.row_count() == 1, "evict_expired leaves the live row alone");

        store.evict_oldest(1);
        expect(store.row_count() == 0, "evict_oldest reclaims what is left");
    }

    std::filesystem::remove(path);

    // Failure is the other channel, and SqliteError is part of the interface even
    // though nothing here can name the code it carries: the database lives under a
    // directory that does not exist, so the open cannot succeed.
    const auto unreachable = temp_db_path("missing")
        .parent_path() / "cppreference-mcp-firewall-absent-dir" / "nested.db";

    try
    {
        const db::SqliteDb broken{unreachable.string()};
        expect(false, "an unopenable path throws instead of yielding a usable store");
    }
    catch (const db::SqliteError& error)
    {
        expect(error.operation() == "open", "the failure names the operation that failed");
        expect(std::string{error.what()}.find("open failed") != std::string::npos,
               "the message names the operation");
    }

    // The parser: std::string in, std::string out. Nothing in this file has seen
    // converter.hpp or gumbo, and the entry point still converts a page and trims
    // the boilerplate off the end of it.
    {
        const char* page = R"(
<html><body>
<h1>std::vector</h1>
<h3>Template parameters</h3>
<p>The type of the elements.</p>
<h3>Example</h3>
<pre><code>std::vector&lt;int&gt; v;</code></pre>
<h3>See also</h3>
<ul><li>std::array</li></ul>
</body></html>)";

        const std::string markdown = parser::convert_html_to_markdown(page);

        expect(markdown.find("Template parameters") != std::string::npos,
               "a real section comes out of the module");
        expect(markdown.find("See also") == std::string::npos,
               "the trailing noise section is still trimmed");
        expect(parser::convert_html_to_markdown("").empty(), "empty html answers empty markdown");

        // The post-processing steps the suite tests on their own, through the same
        // interface a consumer uses.
        expect(parser::fix_cpp_spacing("classMyType") == "class MyType",
               "the keyword spacing pass is reachable");
        expect(parser::fix_urls("[v](</cpp/vector>)") ==
                   "[v](<https://www.cppreference.com/cpp/vector>)",
               "the url rewrite is reachable");
    }

    // The protocol vocabulary: an enum and two aggregates, none of which mentions
    // JSON. If a nlohmann::json ever moves into one of them, this file stops
    // compiling, and the seam boundary is then enforced by the build rather than by
    // a paragraph in AGENTS.md.
    {
        const server::RequestContext ctx{
            .http = true,
            .protocol_version = "2026-07-28",
            .method = "tools/list",
            .name = ""
        };
        expect(ctx.http && ctx.protocol_version == "2026-07-28",
               "the mirrored streamable-HTTP fields are carried");
        expect(server::Era::Legacy != server::Era::Modern &&
                   server::Era::Unknown != server::Era::Modern,
               "the three eras stay distinct");

        const http_policy::RequestHeaders headers{
            .method = "POST",
            .accept = "application/json, text/event-stream",
            .content_type = "application/json",
            .transfer_encoding = "",
            .has_content_length = true,
            .content_length = 512,
            .max_body_bytes = 1024 * 1024
        };
        expect(headers.method == "POST" && headers.content_length == 512,
               "the admission rules read plain facts, not an httplib type");
    }

    // The cache over the store, and the configuration the server builds it from.
    // Neither interface carries JSON: Config hands out section structs, and the
    // loader, its settings table and the document behind them stay in the module.
    {
        const auto cache_path = temp_db_path("cache");
        std::filesystem::remove(cache_path);
        {
            const cache::Cache store{cache_path.string(), 60, 1, 2};

            store.put("page:cpp/span", "<html>span</html>");
            expect(store.get("page:cpp/span").value_or("") == "<html>span</html>",
                   "the cache stores and answers through its own interface");
            expect(store.get("nothing") == std::nullopt,
                   "absence still arrives as a result, not as a failure");
        }
        std::filesystem::remove(cache_path);

        const config::Config defaults{config::DefaultsOnly{}};
        expect(defaults.get_cache_config().default_ttl_seconds == 300,
               "the seeded defaults reach a caller with no JSON type in between");
        expect(defaults.get_server_config().http_port == 8082, "the server section loads");
        expect(defaults.get_cache_config().path == "./cache.db", "a string default survives the read");
    }

    // The HTTP client, constructed and never asked to speak: building the object is
    // enough to show the interface needs no cpp-httplib type to declare one.
    {
        const client::Client remote{"https://example.invalid", std::chrono::seconds{1}, 1, 10};
        expect(client::request_budget_timeouts == 5, "the retry budget constants are exported");
        expect(client::caller_wait_timeouts == client::request_budget_timeouts + 1,
               "and the caller's longer wait is derived from them, not written twice");
    }

    if (failures == 0)
    {
        std::cout << "module firewall: no sqlite, no html_md, no httplib, no JSON in the interfaces\n";
    }

    return failures == 0 ? 0 : 1;
}
