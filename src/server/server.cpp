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

#include "server.hpp"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <unordered_map>

#include "http_policy.hpp"
#include "http_transport.hpp"

import cppreference.cache;
import cppreference.client;
import cppreference.config;
import cppreference.parser;
import cppreference.protocol;

#include <memory>

namespace cppreference::server
{
    namespace
    {
        // Largest JSON-RPC request body accepted over HTTP (1 MiB).
        constexpr size_t max_request_body_bytes = 1024 * 1024;

        // Map common queries to their cppreference page titles
        std::string query_to_title(const std::string& query)
        {
            static const std::unordered_map<std::string, std::string> map = {
                {"std::vector", "cpp/container/vector"},
                {"std::map", "cpp/container/map"},
                {"std::unordered_map", "cpp/container/unordered_map"},
                {"std::string", "cpp/string/basic_string"},
                {"std::shared_ptr", "cpp/memory/shared_ptr"},
                {"std::unique_ptr", "cpp/memory/unique_ptr"},
                {"std::thread", "cpp/thread/thread"},
                {"std::async", "cpp/thread/async"},
                {"std::future", "cpp/thread/future"},
                {"std::promise", "cpp/thread/promise"},
                {"std::atomic", "cpp/atomic/atomic"},
                {"std::mutex", "cpp/thread/mutex"},
                {"std::lock_guard", "cpp/thread/lock_guard"},
                {"std::unique_lock", "cpp/thread/unique_lock"},
                {"std::condition_variable", "cpp/thread/condition_variable"},
                {"std::function", "cpp/utility/functional/function"},
                {"std::bind", "cpp/utility/functional/bind"},
                {"std::make_shared", "cpp/memory/make_shared"},
                {"std::make_unique", "cpp/memory/make_unique"},
                {"std::optional", "cpp/utility/optional/optional"},
                {"std::variant", "cpp/utility/variant/variant"},
                {"std::any", "cpp/utility/any/any"},
                {"std::tuple", "cpp/utility/tuple/tuple"},
                {"std::pair", "cpp/utility/pair/pair"},
                {"std::array", "cpp/array/array"},
                {"std::deque", "cpp/container/deque"},
                {"std::list", "cpp/container/list"},
                {"std::forward_list", "cpp/container/forward_list"},
                {"std::set", "cpp/container/set"},
                {"std::unordered_set", "cpp/container/unordered_set"},
                {"std::stack", "cpp/container/stack"},
                {"std::queue", "cpp/container/queue"},
                {"std::priority_queue", "cpp/container/priority_queue"},
                {"std::algorithm", "cpp/algorithm/algorithm"},
                {"std::sort", "cpp/algorithm/sort"},
                {"std::find", "cpp/algorithm/find"},
                {"std::transform", "cpp/algorithm/transform"},
                {"std::copy", "cpp/algorithm/copy"},
                {"std::move", "cpp/utility/move/move"},
                {"std::forward", "cpp/utility/forward/forward"},
                {"std::swap", "cpp/utility/swap/swap"},
                {"std::enable_shared_from_this", "cpp/memory/enable_shared_from_this"},
                {"std::weak_ptr", "cpp/memory/weak_ptr"},
                {"std::iostream", "cpp/io/cin"},
                {"std::ifstream", "cpp/io/basic_ifstream"},
                {"std::ofstream", "cpp/io/basic_ofstream"},
                {"std::stringstream", "cpp/io/basic_stringstream"},
                {"std::filesystem", "cpp/filesystem/directory_iterator"},
                {"std::chrono", "cpp/chrono/chrono"},
                {"std::regex", "cpp/regex/regex"},
                {"uint64_t", "cpp/utility/integer/uint64_t"},
                {"int64_t", "cpp/utility/integer/int64_t"},
                {"int32_t", "cpp/utility/integer/int32_t"},
                {"int8_t", "cpp/utility/integer/int8_t"},
                {"size_t", "cpp/utility/integer/size_t"},
                {"ptrdiff_t", "cpp/utility/integer/ptrdiff_t"},
                {"nullptr_t", "cpp/utility/nullptr_t/nullptr_t"},
            };

            auto it = map.find(query);
            if (it != map.end())
            {
                return it->second;
            }

            // Strip "std::" prefix and try common namespaces
            std::string base = query;
            if (base.substr(0, 5) == "std::")
            {
                base = base.substr(5);
            }

            // Remove template parameters
            auto lt = base.find('<');
            if (lt != std::string::npos)
            {
                base = base.substr(0, lt);
            }

            // Try common namespaces
            if (base == "vector" || base == "map" || base == "set" || base == "deque" ||
                base == "list" || base == "array" || base == "stack" || base == "queue" ||
                base == "unordered_map" || base == "unordered_set" || base == "forward_list")
            {
                return "cpp/container/" + base;
            }
            if (base == "string" || base == "wstring")
            {
                return "cpp/string/basic_string";
            }
            if (base == "shared_ptr" || base == "unique_ptr" || base == "weak_ptr" ||
                base == "make_shared" || base == "make_unique" || base == "atomic" ||
                base == "enable_shared_from_this")
            {
                return "cpp/memory/" + base;
            }
            if (base == "thread" || base == "async" || base == "future" || base == "promise" ||
                base == "mutex" || base == "lock_guard" || base == "unique_lock" ||
                base == "condition_variable")
            {
                return "cpp/thread/" + base;
            }
            if (base == "optional" || base == "variant" || base == "any" || base == "tuple" ||
                base == "pair" || base == "function" || base == "bind" ||
                base == "move" || base == "forward" || base == "swap")
            {
                return "cpp/utility/" + base;
            }
            if (base == "algorithm" || base == "sort" || base == "find" || base == "transform" ||
                base == "copy")
            {
                return "cpp/algorithm/" + base;
            }
            if (base == "filesystem" || base == "chrono" || base == "regex")
            {
                return "cpp/" + base;
            }

            // Fallback: try cpp/ prefix
            return "cpp/" + base;
        }

        // Written by the thread that enters listen() and read by the one that
        // receives the signal, so it is atomic: a plain pointer would be a data
        // race, and the handler must never observe a half-published value.
        std::atomic<httplib::Server*> g_http_server{nullptr};

        void shutdown_handler(int)
        {
            // exchange, not load: exactly one signal can claim the pointer, so
            // stop() runs once however many times the terminal or the supervisor
            // insists. Relaxed is enough — the pointer is the only thing this
            // handler synchronises, and no other memory depends on it.
            if (auto* server = g_http_server.exchange(nullptr, std::memory_order_relaxed))
            {
                server->stop();
            }
        }
    } // namespace

    Server::Server(const config::Config& cfg)
        : config_{cfg}
          , client_{
              cfg.get_client_config().base_url,
              std::chrono::seconds{cfg.get_client_config().timeout_seconds},
              cfg.get_client_config().max_retries,
              cfg.get_client_config().rate_limit_retry_delay_ms
          }
          , cache_{
              cfg.get_cache_config().path,
              // TTL is a size_t in configuration but signed here on purpose:
              // it is added to a wall-clock time in SqliteDb::put.
              static_cast<int64_t>(cfg.get_cache_config().default_ttl_seconds),
              cfg.get_cache_config().max_size_mb
          }
          , pool_{cfg.get_server_config().thread_pool_size}
          , protocol_{
              [this](const nlohmann::json& params) -> nlohmann::json
              {
                  auto future = pool_.submit([this, params]() -> nlohmann::json
                  {
                      try
                      {
                          return handle_tools_call_sync(params);
                      }
                      catch (const std::exception& e)
                      {
                          log_message(std::format("Exception in handle_tools_call_sync: {}", e.what()));
                          throw;
                      }
                  });

                  // The client stops retrying on its own budget, which is one
                  // timeout shorter than this wait, so timing out here means
                  // the request wedged rather than merely backed off.
                  auto timeout = std::chrono::seconds{
                      config_.get_client_config().timeout_seconds *
                      client::caller_wait_timeouts
                  };
                  if (future.wait_for(timeout) != std::future_status::ready)
                  {
                      return nlohmann::json{
                          {"resultType", "complete"},
                          {
                              "content", nlohmann::json::array({
                                  nlohmann::json{{"type", "text"}, {"text", "Request timed out"}}
                              })
                          },
                          {"isError", true},
                          {"_meta", Protocol::result_meta()}
                      };
                  }
                  return future.get();
              }
          }
    {
        // server.http_port is validated to 1024..65535, so the HTTP transport
        // is always available.
        http_server_ = std::make_unique<httplib::Server>();
        // httplib bounds Content-Length bodies itself; the pre-routing handler
        // covers the framings it leaves unbounded (chunked, and bodies with no
        // Content-Length) before any of the body is buffered.
        http_server_->set_payload_max_length(max_request_body_bytes);

        http_server_->set_pre_routing_handler(
            [](const httplib::Request& req, httplib::Response& res)
            {
                const auto verdict = http_policy::check_request(http_policy::RequestHeaders{
                    .method = req.method,
                    .accept = req.has_header("Accept") ? req.get_header_value("Accept") : std::string{},
                    .content_type = req.has_header("Content-Type")
                                        ? req.get_header_value("Content-Type")
                                        : std::string{},
                    .transfer_encoding = req.has_header("Transfer-Encoding")
                                             ? req.get_header_value("Transfer-Encoding")
                                             : std::string{},
                    .has_content_length = req.has_header("Content-Length"),
                    .content_length = req.has_header("Content-Length")
                                          ? req.get_header_value_u64("Content-Length")
                                          : 0,
                    .max_body_bytes = max_request_body_bytes
                });

                if (!verdict)
                {
                    res.set_content(
                        verdict.body().dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
                        "application/json");
                    res.status = verdict.status;
                    return httplib::Server::HandlerResponse::Handled;
                }
                return httplib::Server::HandlerResponse::Unhandled;
            });

        http_server_->Post("/", [this](const httplib::Request& req, httplib::Response& res)
        {
            handle_http_request(protocol_, req, res);
        });

        g_http_server = http_server_.get();
    }

    Server::~Server()
    {
        shutdown();
    }

    void Server::shutdown()
    {
        if (http_server_)
        {
            http_server_->stop();
            http_server_.reset();
            g_http_server = nullptr;
        }
    }

    void Server::run()
    {
        std::setvbuf(stderr, nullptr, _IONBF, 0);

        log_message("Starting cppreference MCP server");

        // HTTP-only transport: the constructor always builds the listener,
        // because configuration requires http_port in 1024..65535. The stdio
        // transport was removed, along with port 0, which used to select it.
        const unsigned int http_port = config_.get_server_config().http_port;
        log_message(std::format("HTTP server starting on port {}", http_port));
        log_message(std::format("Cache initialized: {}", config_.get_cache_config().path));

        // Deliberately minimal, and sound for the pinned cpp-httplib v0.16.0:
        // Server::stop() reads is_running_ (std::atomic<bool>), exchanges
        // svr_sock_ (std::atomic<socket_t>, where socket_t is int, so both are
        // always lock-free), then calls shutdown(2) and close(2). No mutex is
        // taken on that path, and those two syscalls are in the POSIX
        // async-signal-safe table, so a handler may legitimately do this.
        //
        // The exchange, rather than a load, makes the shutdown one-shot: a second
        // SIGINT or SIGTERM finds nothing and returns. That also keeps the
        // Debug-only assert inside stop() out of reach, since it would need a
        // second call while is_running_ is still set.
        std::signal(SIGINT, shutdown_handler);
        std::signal(SIGTERM, shutdown_handler);

        if (!http_server_->listen("", static_cast<int>(http_port)))
        {
            log_message("Failed to start HTTP server");
        }

        g_http_server = nullptr;
    }

    nlohmann::json Server::handle_tools_call_sync(const nlohmann::json& params)
    {
        auto tool_params = params.value("arguments", nlohmann::json::object());
        std::string query{tool_params.value("query", "")};

        if (query.empty())
        {
            return nlohmann::json{
                {"resultType", "complete"},
                {
                    "content", nlohmann::json::array({
                        nlohmann::json{{"type", "text"}, {"text", "Missing 'query' parameter"}}
                    })
                },
                {"isError", true},
                {"_meta", Protocol::result_meta()}
            };
        }

        // Strip template arguments for search (e.g., "std::shared_ptr<int>" → "std::shared_ptr")
        std::string search_query = query;
        if (auto lt = search_query.find('<'); lt != std::string::npos)
        {
            search_query = search_query.substr(0, lt);
        }

        auto [title_opt, retries] = client_.search(search_query);
        std::string title;

        if (title_opt.has_value())
        {
            title = title_opt.value();
            if (retries > 0)
            {
                log_message(std::format("Search succeeded after {} retries", retries));
            }
        }
        else
        {
            title = query_to_title(query);
            if (retries > 0)
            {
                log_message(std::format("Search failed for \"{}\" after {} retries, using fallback title: {}",
                                        search_query, retries, title));
            }
            else
            {
                log_message(std::format("No search results for \"{}\", using fallback title: {}", search_query, title));
            }
        }

        std::string content;
        std::string html;
        bool has_cache = false;

        if (config_.get_cache_config().enabled)
        {
            // A cache that cannot be read is a cache miss, not a failed request:
            // the page is one network round trip away either way. The distinction
            // is logged, because "miss" and "the store is broken" want different
            // answers from whoever is reading the logs.
            try
            {
                const auto cached = cache_.get("page:" + title);

                if (cached.has_value())
                {
                    content = std::move(*cached);
                    has_cache = true;
                    log_message(std::format("Cache hit for: {}", title));
                }
                else
                {
                    log_message(std::format("Cache miss for: {}", title));
                }
            }
            catch (const std::exception& e)
            {
                log_message(std::format("Cache read failed for \"{}\": {}", title, e.what()));
            }
        }

        if (!has_cache)
        {
            html = client_.get_page_html(title).value_or("");

            if (!html.empty())
            {
                try
                {
                    content = cppreference::parser::convert_html_to_markdown(html);

                    if (config_.get_cache_config().enabled)
                    {
                        // Its own boundary: a page that parsed fine must not turn
                        // into an error response because the cache rejected the
                        // write. Nothing here rethrows, so the outer catch below
                        // stays a parser-only report.
                        try
                        {
                            cache_.put("page:" + title, content);
                        }
                        catch (const std::exception& e)
                        {
                            log_message(std::format("Cache write failed for \"{}\": {}", title,
                                                    e.what()));
                        }
                    }
                }
                catch (const std::exception& e)
                {
                    log_message(std::format("Parser error: {}", e.what()));
                    content = "Error parsing documentation: " + std::string(e.what());
                }
            }
        }

        if (content.empty())
        {
            content = "No documentation found.";
        }

        if (config_.get_content_config().dump_files && !html.empty())
        {
            try
            {
                std::filesystem::create_directories("files");
                std::string safe_title = title;
                std::ranges::replace(safe_title, '/', '_');
                std::ranges::replace(safe_title, ' ', '_');

                std::string markdown_path = "files/" + safe_title + ".md";
                std::string html_path = "files/" + safe_title + ".html";

                std::ofstream(markdown_path) << content;
                std::ofstream(html_path) << html;

                log_message(std::format("Dumped: {}, and {}", markdown_path, html_path));
            }
            catch (const std::exception& e)
            {
                log_message(std::format("File dump error: {}", e.what()));
            }
        }

        bool is_error = (content == "No documentation found.");
        return nlohmann::json{
            {"resultType", "complete"},
            {
                "content", nlohmann::json::array({
                    nlohmann::json{{"type", "text"}, {"text", content}}
                })
            },
            {"isError", is_error},
            {"_meta", Protocol::result_meta()}
        };
    }

    void Server::log_message(const std::string_view message)
    {
        std::lock_guard<std::mutex> lock{log_mutex_};
        std::cerr << message << '\n';
    }
} // namespace cppreference::server
