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

#include "file_dump.hpp"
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
        // A relative path named in config.json belongs to the program, not to
        // whoever launched it. The working directory is not a configuration
        // decision -- the same rule that keeps config.json beside the binary -- so
        // this resolves against that directory: the cache file and the dumps land in
        // the same place however the process is started. An absolute path is taken as
        // written, and so is a relative one when the platform cannot say where the
        // executable lives.
        std::filesystem::path resolve_data_path(const std::string& configured)
        {
            std::filesystem::path path{configured};

            if (path.is_absolute())
            {
                return path;
            }

            const auto dir = config::executable_directory();

            return dir.empty() ? path : (dir / path).lexically_normal();
        }

        // Largest JSON-RPC request body accepted over HTTP (1 MiB).
        constexpr size_t max_request_body_bytes = 1024 * 1024;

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
              // Cache takes the path as text, which is what configuration stores.
              resolve_data_path(cfg.get_cache_config().path).string(),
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
                  const auto timeout = std::chrono::seconds{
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

    void Server::shutdown() const
    {
        // Asks the listener to exit and does nothing else. The thread that called
        // run() owns the httplib::Server until listen() returns, and that loop still
        // writes its own members on the way out — resetting the pointer here freed
        // the object under it, which AddressSanitizer caught as a test stopped the
        // server from another thread. ~Server() destroys it, so a caller that ran
        // the listener on its own thread has to join that thread first and then let
        // the Server go.
        //
        // This is the same call the signal handler makes, so the shutdown path a
        // supervisor uses is the one production already exercises.
        if (http_server_)
        {
            http_server_->stop();
        }

        // Nothing left for a signal to claim: stop() has already been asked for.
        g_http_server = nullptr;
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
        // The resolved path, because the configured one is often relative and the
        // operator needs to know which file is actually being written.
        log_message(std::format("Cache initialized: {}",
                                resolve_data_path(config_.get_cache_config().path).string()));

        // Worth the line: a converter change empties the store, and a run of cache
        // misses that nobody logged reads as a broken cache rather than as a build
        // that replaced the output the rows held.
        if (cache_.cleared_on_open())
        {
            log_message("Cache cleared: its rows were written by a different converter");
        }

        // The dump directory is evidence for one run, not an archive. Emptying it
        // here is what makes `files/` answer "what does this build produce" rather
        // than "what has any build produced": a page served from the cache is not
        // converted again, so its dump would otherwise survive from an older build
        // with nothing to distinguish the two.
        if (config_.get_content_config().dump_files)
        {
            const auto dumps = resolve_data_path("files");

            try
            {
                file_dump::reset(dumps);
                log_message(std::format("Dump directory cleared: {}", dumps.string()));
            }
            catch (const std::exception& e)
            {
                log_message(std::format("File dump error: {}", e.what()));
            }
        }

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

        if (!title_opt.has_value())
        {
            // No guessed title: cppreference's own search is the only thing that
            // decides where a name lives. A mapping table here answered for pages
            // the search never found, and it could not be kept correct as the
            // site's structure changed.
            log_message(std::format("No search results for \"{}\" after {} retries", search_query,
                                    retries));

            return nlohmann::json{
                {"resultType", "complete"},
                {
                    "content", nlohmann::json::array({
                        nlohmann::json{
                            {"type", "text"},
                            {"text", std::format("No cppreference page found for '{}'", search_query)}
                        }
                    })
                },
                {"isError", true},
                {"_meta", Protocol::result_meta()}
            };
        }

        const std::string title = *title_opt;
        if (retries > 0)
        {
            log_message(std::format("Search succeeded after {} retries", retries));
        }

        std::string content;
        std::string html;
        bool has_cache = false;
        // Whether `content` is converter output rather than an error message. A cache
        // hit is one by construction -- the store holds nothing else -- and a page
        // that was just converted becomes one here.
        bool is_converted = false;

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
                    is_converted = true;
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
                    is_converted = true;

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

        if (config_.get_content_config().dump_files && is_converted)
        {
            try
            {
                const auto dumps = resolve_data_path("files");

                // The directory exists because the start-up reset created it. Asked
                // for again here because that reset refuses a path it cannot vouch
                // for -- relative, or a symbolic link -- and a refused reset must
                // degrade to dumping where it always dumped, not to no dumps at all.
                std::filesystem::create_directories(dumps);

                file_dump::write(dumps, title, content, html);

                // The path comes from the query, not from the command: write() acts
                // and reports failure by throwing, so there is no return value here
                // to treat as a status. A cache hit has no HTML to write -- the store
                // holds the converted markdown, not the page -- and says so, because a
                // missing .html would otherwise read as a half-finished dump.
                const auto markdown_path = file_dump::markdown_path(dumps, title);

                log_message(html.empty()
                                ? std::format("Dumped: {} (cache hit; no .html)",
                                              markdown_path.string())
                                : std::format("Dumped: {} (.md and .html)", markdown_path.string()));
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
