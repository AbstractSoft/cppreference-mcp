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

// Integration tests: the server as an operator meets it. A real listener on a
// loopback port, a real JSON-RPC request over a socket, and a mock cppreference.com
// answering the HTTP client. Admission, era dispatch, the tool handler, the parser
// and the SQLite cache are therefore exercised together, through the same code path
// a client drives, rather than each one behind a stub.
//
// Nothing leaves this process: client.base_url points at the mock and cache.path at
// a temporary directory that TearDown deletes. Each test gets its own listener on a
// port the kernel assigned, so the tests are independent and ctest may run them in
// any order — including all of them inside one process, which is how the suite is
// usually run by hand.

#include "gtest/gtest.h"

import cppreference.config;

#include "server/server.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>

using namespace cppreference::server;
using cppreference::config::Config;

namespace
{
    namespace fs = std::filesystem;
    using namespace std::chrono_literals;

    // The wire names a client mirrors into headers for the 2026-07-28 revision. The
    // server reads them by these literals, and so does the test: a rename on either
    // side has to show up as a failure here rather than as two matching typos.
    constexpr const char* header_protocol_version = "MCP-Protocol-Version";
    constexpr const char* header_method = "Mcp-Method";
    constexpr const char* header_name = "Mcp-Name";

    constexpr const char* accept_both = "application/json, text/event-stream";
    constexpr const char* tool = "cppreference-lookup";

    // A port the kernel says is free. Bound to nothing and closed again, so there is
    // a window in which another process could claim it; that is what the retry in
    // the fixture is for, and it is the same trade every local test server makes.
    int reserve_free_port()
    {
        for (int attempt = 0; attempt < 32; ++attempt)
        {
            const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
            if (fd < 0)
            {
                continue;
            }

            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            address.sin_port = 0;

            int port = 0;
            if (::bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0)
            {
                socklen_t length = sizeof(address);
                if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address), &length) == 0)
                {
                    port = ntohs(address.sin_port);
                }
            }

            ::close(fd);
            if (port != 0)
            {
                return port;
            }
        }

        return 0;
    }

    // cppreference.com, reduced to what this project asks of it: a search page whose
    // results link one /cpp/... path, and the rendered page behind that path. Both
    // are counted, because which endpoint was reached, and how often, is what the
    // retry and cache tests assert on.
    class MockCppreference
    {
    public:
        MockCppreference()
            : port_{reserve_free_port()}
        {
            server_.Get("/index.php",
                        [this](const httplib::Request& req, httplib::Response& res)
                        {
                            // Counted before the reply is decided, so a test can tell
                            // "the client retried" from "the client got a result".
                            ++search_attempts_;

                            if (rate_limit_backlog_ > 0)
                            {
                                --rate_limit_backlog_;
                                res.status = 429;
                                res.set_content("Please slow down.", "text/plain");
                                return;
                            }

                            ++searches_;

                            // The client percent-encodes the query; httplib hands the
                            // decoded value back, so the map is keyed on plain text.
                            const auto term = req.get_param_value("search");

                            // MediaWiki's direct hit: the search redirects to the
                            // article instead of listing anything. This is the case
                            // that used to return a navigation link as the answer.
                            if (term == "std::ranges::sort")
                            {
                                ++redirects_;
                                res.status = 302;
                                res.set_header("Location",
                                               base_url() + "/cpp/experimental/ranges/algorithm/sort");
                                return;
                            }

                            // A page that is not a search result at all: no results
                            // marker anywhere, so nothing may be inferred from its links.
                            if (term == "notasearch")
                            {
                                ++redirects_;
                                res.set_content(article_with_navigation_only(), "text/html");
                                return;
                            }

                            const auto found = titles_.find(term);

                            res.set_content(found == titles_.end() ? no_results_page()
                                                                    : results_page(found->second),
                                            "text/html");
                        });

            // One route per title the search can resolve, registered rather than
            // pattern-matched: the mock should not depend on a regex dialect.
            for (const auto& [term, title] : titles_)
            {
                server_.Get("/" + title,
                            [this](const httplib::Request&, httplib::Response& res)
                            {
                                ++pages_;
                                res.set_content(page(), "text/html");
                            });
            }

            // The redirect target: an article whose first links are navigation, which
            // is exactly what the search must not mistake for a result.
            server_.Get("/cpp/experimental/ranges/algorithm/sort",
                        [this](const httplib::Request&, httplib::Response& res)
                        {
                            ++pages_;
                            res.set_content(redirect_target_article(), "text/html");
                        });

            listening_ = server_.bind_to_port("127.0.0.1", port_);
            if (listening_)
            {
                thread_ = std::thread([this]
                {
                    server_.listen_after_bind();
                });
            }
        }

        ~MockCppreference()
        {
            server_.stop();
            if (thread_.joinable())
            {
                thread_.join();
            }
        }

        MockCppreference(const MockCppreference&) = delete;
        MockCppreference& operator=(const MockCppreference&) = delete;

        [[nodiscard]] bool listening() const { return listening_; }
        [[nodiscard]] std::string base_url() const { return "http://127.0.0.1:" + std::to_string(port_); }

        [[nodiscard]] int searches() const { return searches_.load(); }
        [[nodiscard]] int redirects() const { return redirects_.load(); }
        [[nodiscard]] int search_attempts() const { return search_attempts_.load(); }
        [[nodiscard]] int pages() const { return pages_.load(); }

        // The next N searches answer 429 before the mock starts returning results.
        void rate_limit(int times) { rate_limit_backlog_ = times; }

    private:
        [[nodiscard]] static std::string results_page(const std::string& title)
        {
            // mw-search-results and the href are the two things the client looks for.
            return "<html><body><div class=\"mw-search-results\"><ul><li><a href=\"/" + title +
                "\">" + title + "</a></li></ul></div></body></html>";
        }

        [[nodiscard]] static std::string no_results_page()
        {
            return "<html><body><p>There were no results matching the query.</p></body></html>";
        }

        // What the 302 lands on. The only /cpp/ links near the top are the site's own
        // navigation; the entity's page is the one carrying the marker below them, and
        // the title is nowhere in a link at all.
        [[nodiscard]] static std::string redirect_target_article()
        {
            return R"(<html><head><title>std::ranges::sort - cppreference</title></head><body>
<h1>std::ranges::sort</h1>
<p>Defined in header <a href="/cpp/header/algorithm">(&lt;algorithm&gt;)</a> ·
<a href="/cpp/compiler_support">Compiler support</a> ·
<a href="/cpp/ranges">Ranges library</a></p>
<h3>Template parameters</h3>
<ul><li>R - the range to sort</li></ul>
<h3>Example</h3>
<pre><code>#include &lt;algorithm&gt;
#include &lt;vector&gt;
int main() { std::vector&lt;int&gt; v{3,1,2}; std::ranges::sort(v); }</code></pre>
<p>RANGESORTMARK-the-article-the-redirect-named</p>
</body></html>)";
        }

        // A page with no results markup: the client must refuse rather than read a
        // title out of whatever links it happens to contain.
        [[nodiscard]] static std::string article_with_navigation_only()
        {
            return R"(<html><body><h1>Some page</h1>
<p><a href="/cpp/language">Language support library</a></p>
<p><a href="/cpp/container">Containers library</a></p>
</body></html>)";
        }

        // Shaped like a rendered cppreference page in the one way that matters: the
        // parser extracts from its first ### section, so a page without an <h3>
        // converts to nothing at all.
        [[nodiscard]] static std::string page()
        {
            return R"(<html><head><title>std::vector</title></head><body>
<h1>std::vector</h1>
<p>Defined in header &lt;vector&gt;</p>
<h3>Template parameters</h3>
<ul><li>T - the element type</li><li>Allocator - the allocator to use</li></ul>
<h3>Member functions</h3>
<ul><li>at - accesses the specified element with bounds checking</li></ul>
<h3>Notes</h3>
<p>GRIDMARK-mock-page-parsed</p>
</body></html>)";
        }

        int port_;
        httplib::Server server_;
        std::thread thread_;
        bool listening_ = false;
        std::atomic<int> searches_{0};
        std::atomic<int> redirects_{0};
        std::atomic<int> search_attempts_{0};
        std::atomic<int> pages_{0};
        std::atomic<int> rate_limit_backlog_{0};
        std::map<std::string, std::string> titles_{
            {"vector", "cpp/container/vector"},
            {"std::vector", "cpp/container/vector"},
            {"string", "cpp/string/basic_string"}
        };
    };

    // One server, one mock upstream, one temporary directory per test.
    class IntegrationTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            ASSERT_TRUE(upstream_.listening()) << "the mock upstream never bound a port";

            dir_ = fs::temp_directory_path() /
                ("cppreference-mcp-integration-" + std::to_string(::getpid()) + "-" +
                    std::to_string(counter_.fetch_add(1)));
            fs::remove_all(dir_);
            fs::create_directories(dir_);
            config_path_ = (dir_ / "config.json").string();

            port_ = reserve_free_port();
            ASSERT_GT(port_, 0) << "no free loopback port to bind";

            write_config();
            ASSERT_TRUE(fs::exists(config_path_));

            server_ = std::make_unique<Server>(Config{config_path_});
            runner_ = std::thread([this]
            {
                server_->run();
            });

            ASSERT_TRUE(wait_until_ready())
                << "the listener never accepted a connection on port " << port_;
        }

        void TearDown() override
        {
            // Order matters. shutdown() only asks the listener to exit; the thread
            // inside run() still owns that object until listen() returns, so the
            // join comes before the Server is destroyed. Doing it the other way
            // round is a use-after-free, which is what AddressSanitizer reported
            // when the reset happened inside shutdown().
            if (server_)
            {
                server_->shutdown();
            }
            if (runner_.joinable())
            {
                runner_.join();
            }
            server_.reset();

            std::error_code ignored;
            fs::remove_all(dir_, ignored);
        }

        void write_config() const
        {
            const nlohmann::json document{
                {"cache",
                    {
                        {"enabled", true},
                        {"path", (dir_ / "cache.db").string()},
                        {"default_ttl_seconds", 300},
                        {"max_size_mb", 50}
                    }},
                {"client",
                    {
                        {"base_url", upstream_.base_url()},
                        {"timeout_seconds", 5},
                        {"rate_limit_retry_delay_ms", 10},
                        {"max_retries", 1}
                    }},
                {"content", {{"dump_files", false}}},
                {"server", {{"thread_pool_size", 4}, {"http_port", port_}}}
            };

            std::ofstream out{config_path_};
            out << document.dump(2);
        }

        [[nodiscard]] bool wait_until_ready() const
        {
            for (int attempt = 0; attempt < 100; ++attempt)
            {
                const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
                if (fd < 0)
                {
                    return false;
                }

                sockaddr_in address{};
                address.sin_family = AF_INET;
                address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                address.sin_port = htons(static_cast<unsigned short>(port_));

                const bool reachable = ::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
                ::close(fd);

                if (reachable)
                {
                    return true;
                }

                std::this_thread::sleep_for(50ms);
            }

            return false;
        }

        // ── Requests ────────────────────────────────────────────────────────

        // A handshake-era request: no params._meta, no mirrored headers.
        [[nodiscard]] httplib::Result post_legacy(const nlohmann::json& request) const
        {
            httplib::Headers headers{{"Accept", accept_both}};
            return client().Post("/", headers, request.dump(), "application/json");
        }

        // A 2026-07-28 request, with the body's method and tool name mirrored into
        // the headers the revision requires.
        [[nodiscard]] httplib::Result post_modern(nlohmann::json request, const std::string& mirror_name = "") const
        {
            nlohmann::json meta{
                {meta_protocol_version, mcp_protocol_version},
                {meta_client_info, {{"name", "integration-test"}, {"version", "1"}}},
                {meta_client_capabilities, nlohmann::json::object()}
            };

            request["params"]["_meta"] = std::move(meta);

            const std::string method = request.value("method", std::string{});
            httplib::Headers headers{
                {"Accept", accept_both},
                {header_protocol_version, mcp_protocol_version},
                {header_method, method}
            };

            if (!mirror_name.empty())
            {
                headers.emplace(header_name, mirror_name);
            }

            return client().Post("/", headers, request.dump(), "application/json");
        }

        // A modern request whose mirrored headers the caller has to fix up by hand,
        // for the cases that deliberately get them wrong.
        [[nodiscard]] httplib::Result post_raw(const nlohmann::json& request,
                                               const httplib::Headers& headers) const
        {
            return client().Post("/", headers, request.dump(), "application/json");
        }

        [[nodiscard]] static nlohmann::json envelope(const std::string& method,
                                                      const nlohmann::json& params,
                                                      int id = 1)
        {
            return nlohmann::json{
                {"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}
            };
        }

        [[nodiscard]] nlohmann::json lookup_arguments(const std::string& query) const
        {
            return nlohmann::json{{"name", tool}, {"arguments", {{"query", query}}}};
        }

        [[nodiscard]] httplib::Client client() const
        {
            httplib::Client cli{"http://127.0.0.1:" + std::to_string(port_)};
            cli.set_connection_timeout(5, 0);
            cli.set_read_timeout(15, 0);
            return cli;
        }

        // An unframed request written straight to the socket, for the admission rules
        // a well-behaved client cannot get wrong: a body with no Content-Length, and
        // a header that claims more than the limit while the client sends almost none
        // of it. The reply is read from the wire rather than through httplib, because
        // these are the requests whose framing a client library would repair.
        [[nodiscard]] std::string send_raw_request(const std::string& request) const
        {
            const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
            if (fd < 0)
            {
                return {};
            }

            // A listener that rejects a request from its headers may close before
            // the write finishes, and the default disposition of SIGPIPE is to kill
            // the process. Both spellings of "don't" are here because the socket
            // options differ; the deadline is set first so a silent server cannot
            // hang the suite.
#ifdef SO_NOSIGPIPE
            const int no_sigpipe = 1;
            ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof(no_sigpipe));
#endif

            timeval timeout{.tv_sec = 5, .tv_usec = 0};
            ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
            ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            address.sin_port = htons(static_cast<unsigned short>(port_));

            if (::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0)
            {
                ::close(fd);
                return {};
            }

#ifdef MSG_NOSIGNAL
            ::send(fd, request.data(), request.size(), MSG_NOSIGNAL);
#else
            ::send(fd, request.data(), request.size(), 0);
#endif

            std::string response;
            char buffer[1024];
            for (ssize_t read = ::recv(fd, buffer, sizeof(buffer), 0); read > 0;
                 read = ::recv(fd, buffer, sizeof(buffer), 0))
            {
                response.append(buffer, static_cast<size_t>(read));
            }

            ::close(fd);
            return response;
        }

        static std::atomic<int> counter_;

        fs::path dir_;
        std::string config_path_;
        int port_ = 0;
        MockCppreference upstream_;
        std::unique_ptr<Server> server_;
        std::thread runner_;
    };

    std::atomic<int> IntegrationTest::counter_{0};

    // Fails the test when the transport did not answer, with the reason in the
    // message rather than in a segfault on an empty Result.
    void expect_result(const httplib::Result& result)
    {
        ASSERT_TRUE(result) << result.error();
    }

    // ── Reading a reply ─────────────────────────────────────────────────────
    //
    // nlohmann's const operator[] asserts on a key that is not there, and an
    // assertion kills the whole test binary rather than one test; indexing a
    // temporary, which is the non-const overload, silently inserts a null and can
    // then compare equal to what the test expected. Neither is a useful failure, so
    // every field a test wants comes through these, and a reply in the wrong shape
    // reads as an empty value that the EXPECT reports.

    [[nodiscard]] nlohmann::json parse_reply(const httplib::Result& result)
    {
        expect_result(result);
        auto body = nlohmann::json::parse(result->body, nullptr, false);
        return body.is_discarded() ? nlohmann::json::object() : body;
    }

    [[nodiscard]] nlohmann::json envelope_part(const nlohmann::json& body, const std::string& key)
    {
        return (body.contains(key) && body[key].is_object()) ? body[key] : nlohmann::json::object();
    }

    // The JSON-RPC error code, or 0 when the reply carries no error at all — no
    // server code uses 0, so a missing error never matches an expected one.
    [[nodiscard]] int error_code(const nlohmann::json& body)
    {
        return envelope_part(body, "error").value("code", 0);
    }

    [[nodiscard]] nlohmann::json error_data(const nlohmann::json& body)
    {
        return envelope_part(body, "error").value("data", nlohmann::json::object());
    }

    [[nodiscard]] nlohmann::json result_of(const nlohmann::json& body)
    {
        return envelope_part(body, "result");
    }

    [[nodiscard]] bool is_error(const nlohmann::json& body)
    {
        return result_of(body).value("isError", false);
    }

    [[nodiscard]] nlohmann::json content_of(const nlohmann::json& body)
    {
        return result_of(body).value("content", nlohmann::json::array());
    }

    [[nodiscard]] std::string content_text(const nlohmann::json& body)
    {
        const auto content = content_of(body);
        if (!content.is_array() || content.empty() || !content[0].is_object())
        {
            return {};
        }

        return content[0].value("text", std::string{});
    }

    [[nodiscard]] std::string first_tool_name(const nlohmann::json& body)
    {
        const auto tools = result_of(body).value("tools", nlohmann::json::array());
        if (!tools.is_array() || tools.empty() || !tools[0].is_object())
        {
            return {};
        }

        return tools[0].value("name", std::string{});
    }
} // namespace

// ── Both eras, end to end ───────────────────────────────────────────────────

TEST_F(IntegrationTest, LegacyHandshakeNegotiatesThenListsTools)
{
    const auto init = post_legacy(envelope("initialize",
                                           {
                                               {"protocolVersion", "2025-06-18"},
                                               {"clientInfo", {{"name", "gtest"}, {"version", "1"}}},
                                               {"capabilities", nlohmann::json::object()}
                                           }));
    expect_result(init);
    EXPECT_EQ(init->status, 200);

    const auto negotiated = parse_reply(init);
    ASSERT_TRUE(negotiated.contains("result")) << negotiated.dump();
    const auto handshake = result_of(negotiated);
    EXPECT_EQ(handshake.value("protocolVersion", std::string{}), "2025-06-18");
    EXPECT_EQ(handshake.at("serverInfo").at("name"), "cppreference-mcp");

    const auto list = post_legacy(envelope("tools/list", nlohmann::json::object(), 2));
    expect_result(list);

    const auto listed = parse_reply(list);
    ASSERT_TRUE(listed.contains("result")) << listed.dump();
    const auto listed_tools = result_of(listed);
    ASSERT_TRUE(listed_tools.contains("tools"));
    EXPECT_EQ(first_tool_name(listed), tool);

    // A handshake-era client never sees the fields that arrived with 2026-07-28.
    EXPECT_FALSE(listed_tools.contains("resultType"));
    EXPECT_FALSE(listed_tools.contains("ttlMs"));
    EXPECT_FALSE(listed_tools.contains("cacheScope"));
    EXPECT_FALSE(listed_tools.contains("_meta"));
}

TEST_F(IntegrationTest, ModernDiscoverAndListCarryTheirMetadata)
{
    const auto discover = post_modern(envelope("server/discover", nlohmann::json::object()));
    expect_result(discover);
    EXPECT_EQ(discover->status, 200);

    const auto found = parse_reply(discover);
    ASSERT_TRUE(found.contains("result")) << found.dump();
    const auto advertised = result_of(found);
    EXPECT_EQ(advertised.value("supportedVersions", nlohmann::json::array()),
              nlohmann::json::array({mcp_protocol_version}));
    EXPECT_EQ(advertised.value("resultType", std::string{}), "complete");
    EXPECT_TRUE(advertised.contains("ttlMs"));
    EXPECT_TRUE(advertised.contains("cacheScope"));
    EXPECT_TRUE(advertised.contains("_meta"));

    const auto list = post_modern(envelope("tools/list", nlohmann::json::object(), 2));
    expect_result(list);

    const auto listed = parse_reply(list);
    ASSERT_TRUE(listed.contains("result")) << listed.dump();
    EXPECT_EQ(first_tool_name(listed), tool);
    EXPECT_EQ(result_of(listed).value("resultType", std::string{}), "complete");
}

TEST_F(IntegrationTest, InitializeIsNotFoundInModernEraAndReachableInLegacy)
{
    const auto modern = post_modern(envelope("initialize", nlohmann::json::object()));
    expect_result(modern);

    // The era decides the status as much as the code: 404 for a client that
    // announced 2026-07-28, and the -32601 it can read.
    EXPECT_EQ(modern->status, 404);
    const auto rejected = parse_reply(modern);
    ASSERT_TRUE(rejected.contains("error")) << rejected.dump();
    EXPECT_EQ(error_code(rejected), -32601);

    const auto legacy = post_legacy(envelope("resources/list", nlohmann::json::object(), 2));
    expect_result(legacy);

    // The same failure under a handshake era travels as 200, because those clients
    // treat a non-2xx reply as a transport error and never read the body.
    EXPECT_EQ(legacy->status, 200);
    EXPECT_EQ(error_code(parse_reply(legacy)), -32601);
}

TEST_F(IntegrationTest, UnsupportedRevisionReachesTheFallbackListWithoutHeaders)
{
    auto request = envelope("server/discover", nlohmann::json::object());
    request["params"]["_meta"] = nlohmann::json{
        {meta_protocol_version, "2020-01-01"},
        {meta_client_info, {{"name", "integration-test"}, {"version", "1"}}},
        {meta_client_capabilities, nlohmann::json::object()}
    };

    // No mirrored headers at all: the revision is refused before the mirroring is
    // checked, so an old client still learns what to fall back to.
    const auto answer = post_raw(request, {{"Accept", accept_both}});
    expect_result(answer);
    EXPECT_EQ(answer->status, 400);

    const auto body = parse_reply(answer);
    ASSERT_TRUE(body.contains("error")) << body.dump();
    ASSERT_EQ(error_code(body), -32022);

    // The payload a client needs to fall back: the modern revision it asked for
    // is refused, and everything the server does speak is listed.
    const auto supported = error_data(body).value("supported", nlohmann::json::array());
    ASSERT_TRUE(supported.is_array());
    EXPECT_EQ(supported[0], mcp_protocol_version);
    EXPECT_NE(std::find(supported.begin(), supported.end(), nlohmann::json("2025-11-25")),
              supported.end());
}

TEST_F(IntegrationTest, ModernRequestWithMismatchedHeadersIsRejected)
{
    auto request = envelope("ping", nlohmann::json::object());
    request["params"]["_meta"] = nlohmann::json{
        {meta_protocol_version, mcp_protocol_version},
        {meta_client_info, {{"name", "integration-test"}, {"version", "1"}}},
        {meta_client_capabilities, nlohmann::json::object()}
    };

    const auto missing = post_raw(request, {{"Accept", accept_both}, {header_protocol_version, mcp_protocol_version}});
    expect_result(missing);
    EXPECT_EQ(missing->status, 400);
    EXPECT_EQ(error_code(parse_reply(missing)), -32020);

    const auto mismatched = post_raw(request, {{"Accept", accept_both},
            {header_protocol_version, mcp_protocol_version},
            {header_method, "tools/list"}});
    expect_result(mismatched);
    EXPECT_EQ(error_code(parse_reply(mismatched)), -32020);
}

TEST_F(IntegrationTest, PingSucceedsInBothEras)
{
    const auto legacy = post_legacy(envelope("ping", nlohmann::json::object()));
    expect_result(legacy);
    EXPECT_EQ(legacy->status, 200);
    EXPECT_EQ(result_of(parse_reply(legacy)), nlohmann::json::object());

    const auto modern = post_modern(envelope("ping", nlohmann::json::object(), 2));
    expect_result(modern);
    EXPECT_EQ(modern->status, 200);
}

TEST_F(IntegrationTest, NotificationIsAcceptedWithNoBody)
{
    nlohmann::json notification{
        {"jsonrpc", "2.0"}, {"method", "notifications/cancelled"}, {"params", nlohmann::json::object()}
    };

    const auto answer = post_legacy(notification);
    expect_result(answer);
    EXPECT_EQ(answer->status, 202);
    EXPECT_TRUE(answer->body.empty());
}

// ── Transport admission, over a socket rather than a struct ────────────────

TEST_F(IntegrationTest, MethodsOtherThanPostAreRejected)
{
    const auto answer = client().Get("/", {{"Accept", accept_both}});
    expect_result(answer);

    EXPECT_EQ(answer->status, 405);
    const auto body = parse_reply(answer);
    ASSERT_TRUE(body.contains("error")) << body.dump();
    EXPECT_EQ(error_code(body), -32600);
}

TEST_F(IntegrationTest, UnacceptableOrUnparsableContentTypeIsRejected)
{
    const auto wrong_accept = client().Post("/", {{"Accept", "text/plain"}}, "{}", "application/json");
    expect_result(wrong_accept);
    EXPECT_EQ(wrong_accept->status, 406);
    EXPECT_EQ(error_code(parse_reply(wrong_accept)), -32600);

    const auto wrong_type = client().Post("/", {{"Accept", accept_both}}, "{}", "text/plain");
    expect_result(wrong_type);
    EXPECT_EQ(wrong_type->status, 400);
}

TEST_F(IntegrationTest, ChunkedBodyWithoutContentLengthIsRejected)
{
    // Written by hand because a normal client always sends Content-Length, and the
    // rule exists for the ones that do not: the body is refused before any of it is
    // buffered.
    const auto response = send_raw_request(
        "POST / HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Accept: application/json, text/event-stream\r\n"
        "Content-Type: application/json\r\n"
        "Transfer-Encoding: chunked\r\n"
        "Connection: close\r\n"
        "\r\n"
        "2\r\n{}\r\n"
        "0\r\n\r\n");

    EXPECT_NE(response.find("HTTP/1.1 411"), std::string::npos) << response;
    EXPECT_NE(response.find("-32600"), std::string::npos) << response;
}

TEST_F(IntegrationTest, OversizedBodyIsRefusedFromTheHeadersAlone)
{
    // The test claims 2 MiB and sends fifty-odd bytes. A 413 back means the verdict
    // came from Content-Length, before any of a body the server has already decided
    // not to buffer was read — which is the point of running the rule in the
    // pre-routing handler rather than after the payload lands in memory.
    const auto response = send_raw_request(
        "POST / HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Accept: application/json, text/event-stream\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: 2097152\r\n"
        "Connection: close\r\n"
        "\r\n"
        R"({"jsonrpc":"2.0","id":1,"method":"ping","params":{}})");

    EXPECT_NE(response.find("HTTP/1.1 413"), std::string::npos) << response;
    EXPECT_NE(response.find("-32600"), std::string::npos) << response;

    // A well-behaved client that really does send the 2 MiB may see a failed write
    // instead of a 413: the reply is sent and the connection closed while it is
    // still writing, which RFC 9110 allows and cpp-httplib does not paper over. That
    // is why this asserts on the wire rather than through httplib.
}

TEST_F(IntegrationTest, BodyThatIsNotJsonIsAFramingError)
{
    const auto answer = client().Post("/", {{"Accept", accept_both}}, "this is not json", "application/json");
    expect_result(answer);

    // Framing failures answer 400 whatever era the client meant, because the
    // dispatcher never saw a revision to argue about.
    EXPECT_EQ(answer->status, 400);
    EXPECT_EQ(error_code(parse_reply(answer)), -32700);
}

TEST_F(IntegrationTest, BodyThatIsJsonButNotARequestIsInvalid)
{
    const auto answer = client().Post("/", {{"Accept", accept_both}}, "[1,2,3]", "application/json");
    expect_result(answer);
    EXPECT_EQ(answer->status, 400);
    EXPECT_EQ(error_code(parse_reply(answer)), -32600);
}

// ── The tool: search, fetch, parse, cache ──────────────────────────────────

TEST_F(IntegrationTest, LookupFetchesParsesAndServesThePage)
{
    const auto answer = post_legacy(envelope("tools/call", lookup_arguments("vector")));
    expect_result(answer);
    EXPECT_EQ(answer->status, 200);

    const auto body = parse_reply(answer);
    ASSERT_TRUE(body.contains("result")) << body.dump();
    EXPECT_FALSE(is_error(body));

    const auto text = content_text(body);

    // Proof that the parser ran on the fetched HTML rather than the body being
    // echoed: the section heading and a phrase from inside it.
    EXPECT_NE(text.find("Template parameters"), std::string::npos) << text;
    EXPECT_NE(text.find("GRIDMARK-mock-page-parsed"), std::string::npos) << text;

    EXPECT_EQ(upstream_.searches(), 1);
    EXPECT_EQ(upstream_.pages(), 1);
}

TEST_F(IntegrationTest, SecondLookupIsServedFromCache)
{
    const auto first = post_legacy(envelope("tools/call", lookup_arguments("vector")));
    expect_result(first);
    ASSERT_FALSE(is_error(parse_reply(first)));

    const auto second = post_legacy(envelope("tools/call", lookup_arguments("vector"), 2));
    expect_result(second);
    ASSERT_FALSE(is_error(parse_reply(second)));

    // The search runs every call — only the page is cached — but the page is
    // fetched once and read out of SQLite the second time.
    EXPECT_EQ(upstream_.searches(), 2);
    EXPECT_EQ(upstream_.pages(), 1);
    EXPECT_EQ(content_of(parse_reply(second)),
              content_of(parse_reply(first)));

    // The row is on disk under the page title, which is what makes the hit a hit.
    EXPECT_TRUE(fs::exists(dir_ / "cache.db"));
}

TEST_F(IntegrationTest, DifferentQueriesDoNotShareCacheEntries)
{
    for (const auto& query : {"vector", "string"})
    {
        const auto answer = post_legacy(envelope("tools/call", lookup_arguments(query)));
        expect_result(answer);
        ASSERT_FALSE(is_error(parse_reply(answer)));
    }

    EXPECT_EQ(upstream_.searches(), 2);
    EXPECT_EQ(upstream_.pages(), 2);
}

TEST_F(IntegrationTest, TemplateArgumentsAreStrippedBeforeTheSearch)
{
    const auto answer = post_legacy(envelope("tools/call", lookup_arguments("std::vector<int>")));
    expect_result(answer);

    // The mock keys its results on "std::vector", so a reply with content means the
    // angle brackets never reached the query string.
    EXPECT_FALSE(is_error(parse_reply(answer)));
    EXPECT_EQ(upstream_.pages(), 1);
}

TEST_F(IntegrationTest, UnfoundQueryIsReportedWithoutAGuessedTitle)
{
    const auto answer = post_legacy(envelope("tools/call", lookup_arguments("widgetmaker")));
    expect_result(answer);

    const auto body = parse_reply(answer);
    ASSERT_TRUE(body.contains("result")) << body.dump();
    EXPECT_TRUE(is_error(body));
    EXPECT_EQ(content_text(body), "No cppreference page found for 'widgetmaker'");

    // The point of the assertion: the search was asked once, and nothing was fetched
    // after it failed. A page request here means a title was invented for a name
    // cppreference refused.
    EXPECT_EQ(upstream_.searches(), 1);
    EXPECT_EQ(upstream_.pages(), 0);
}

TEST_F(IntegrationTest, SearchThatNeverStopsBeingRateLimitedFailsWithoutAGuessedTitle)
{
    upstream_.rate_limit(100);

    const auto answer = post_legacy(envelope("tools/call", lookup_arguments("vector")));
    expect_result(answer);

    const auto body = parse_reply(answer);
    ASSERT_TRUE(body.contains("result")) << body.dump();
    EXPECT_TRUE(is_error(body));
    EXPECT_EQ(content_text(body), "No cppreference page found for 'vector'");

    // max_retries is 1, so the client tries the search twice and gives up: no
    // result, and no page request behind a name that has none.
    EXPECT_EQ(upstream_.search_attempts(), 2);
    EXPECT_EQ(upstream_.searches(), 0);
    EXPECT_EQ(upstream_.pages(), 0);
}

TEST_F(IntegrationTest, RateLimitedSearchIsRetriedAndSucceeds)
{
    upstream_.rate_limit(1);

    const auto answer = post_legacy(envelope("tools/call", lookup_arguments("vector")));
    expect_result(answer);

    const auto body = parse_reply(answer);
    ASSERT_TRUE(body.contains("result")) << body.dump();
    EXPECT_FALSE(is_error(body));

    // One 429, one retry that got the results page, then the page fetch.
    EXPECT_EQ(upstream_.search_attempts(), 2);
    EXPECT_EQ(upstream_.searches(), 1);
    EXPECT_EQ(upstream_.pages(), 1);
}

TEST_F(IntegrationTest, SearchThatRedirectsToAnArticleFetchesThatArticle)
{
    const auto answer = post_legacy(envelope("tools/call", lookup_arguments("std::ranges::sort")));
    expect_result(answer);

    const auto body = parse_reply(answer);
    ASSERT_TRUE(body.contains("result")) << body.dump();
    EXPECT_FALSE(is_error(body));

    const auto text = content_text(body);
    // The article the redirect named, not the first /cpp/ link on it -- which used to
    // be a navigation entry, and served 149 KB of the compiler-support table.
    EXPECT_NE(text.find("RANGESORTMARK-the-article-the-redirect-named"), std::string::npos) << text;
    EXPECT_NE(text.find("std::ranges::sort"), std::string::npos) << text;

    EXPECT_EQ(upstream_.redirects(), 1);
    EXPECT_EQ(upstream_.pages(), 1);
}

TEST_F(IntegrationTest, PageWithoutResultsMarkupIsNotReadForLinks)
{
    const auto answer = post_legacy(envelope("tools/call", lookup_arguments("notasearch")));
    expect_result(answer);

    const auto body = parse_reply(answer);
    EXPECT_TRUE(is_error(body));
    EXPECT_EQ(content_text(body), "No cppreference page found for 'notasearch'");

    // No page fetched, because no title was invented out of a navigation link.
    EXPECT_EQ(upstream_.pages(), 0);
}

TEST_F(IntegrationTest, MissingQueryIsRejectedBeforeTheHandlerRuns)
{
    const auto answer = post_legacy(envelope("tools/call", nlohmann::json{{"name", tool}}));
    expect_result(answer);

    // The dispatcher validates arguments.query, so an absent one never reaches the
    // handler — which is what makes the handler's own "Missing 'query' parameter"
    // branch unreachable. Asserted here rather than assumed: this is the reply a
    // client actually gets.
    const auto body = parse_reply(answer);
    ASSERT_TRUE(body.contains("error")) << body.dump();
    EXPECT_EQ(error_code(body), -32602);
    EXPECT_EQ(upstream_.searches(), 0);
}

TEST_F(IntegrationTest, UnknownToolNameIsRejectedByName)
{
    const auto answer = post_legacy(envelope("tools/call", nlohmann::json{
        {"name", "cppreference-invent-a-page"}, {"arguments", {{"query", "vector"}}}}));
    expect_result(answer);

    EXPECT_EQ(error_code(parse_reply(answer)), -32602);
    EXPECT_EQ(upstream_.searches(), 0);
}

TEST_F(IntegrationTest, ModernToolsCallNeedsItsNameMirrored)
{
    const auto without = post_modern(envelope("tools/call", lookup_arguments("vector")));
    expect_result(without);
    EXPECT_EQ(error_code(parse_reply(without)), -32020);
    EXPECT_EQ(upstream_.searches(), 0);

    const auto with = post_modern(envelope("tools/call", lookup_arguments("vector"), 2), tool);
    expect_result(with);
    EXPECT_EQ(with->status, 200);

    const auto body = parse_reply(with);
    ASSERT_TRUE(body.contains("result")) << body.dump();
    EXPECT_FALSE(is_error(body));
    EXPECT_EQ(result_of(body).value("resultType", std::string{}), "complete");
    EXPECT_TRUE(result_of(body).contains("_meta"));
}

TEST_F(IntegrationTest, ConcurrentLookupsAreServedFromAWarmedCache)
{
    for (const auto& query : {"vector", "string"})
    {
        const auto warm = post_legacy(envelope("tools/call", lookup_arguments(query)));
        expect_result(warm);
        ASSERT_FALSE(is_error(parse_reply(warm)));
    }

    const int pages_after_warming = upstream_.pages();
    ASSERT_EQ(pages_after_warming, 2);

    std::vector<std::thread> workers;
    std::vector<nlohmann::json> answers(8);

    for (int i = 0; i < 8; ++i)
    {
        workers.emplace_back([this, &answers, i]
        {
            auto cli = client();
            const auto query = (i % 2 == 0) ? "vector" : "string";
            const auto result = cli.Post("/", {{"Accept", accept_both}},
                                         envelope("tools/call", lookup_arguments(query), i).dump(),
                                         "application/json");
            if (result)
            {
                answers[static_cast<size_t>(i)] = parse_reply(result);
            }
        });
    }

    for (auto& worker : workers)
    {
        worker.join();
    }

    // One Client and one Cache are shared by the thread pool; eight readers through
    // the two mutexes must all be answered, and none of them may reach the upstream
    // again.
    for (const auto& answer : answers)
    {
        ASSERT_TRUE(answer.is_object()) << "a concurrent request never got a reply";
        EXPECT_FALSE(is_error(answer));
        EXPECT_NE(content_of(answer)[0].value("text", std::string{}), "");
    }

    EXPECT_EQ(upstream_.pages(), pages_after_warming);
}
