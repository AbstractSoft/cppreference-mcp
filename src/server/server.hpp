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

#ifndef CPPREFERENCE_SERVER_HPP
#define CPPREFERENCE_SERVER_HPP

// Config, the cache and the HTTP client live in modules now; this header is still a
// header — the server is the composition root and its interface carries
// nlohmann::json — so it imports rather than includes. The members below are held
// by value, which is why all three imports have to be here rather than in the
// implementation file: a header that owns storage needs complete types.
import cppreference.cache;
import cppreference.client;
import cppreference.config;

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

#include "protocol.hpp"

#include "thread_pool.hpp"
#include <httplib.h>

namespace cppreference::server
{
    // Re-export from shared library for backward compatibility
    using thread_pool::ThreadPool;

    class Server
    {
    public:
        explicit Server(const config::Config& cfg);
        ~Server();
        void run();

        // Requests that the listener exit. Safe to call from another thread while
        // run() is executing; it does not destroy anything, so the thread running
        // run() must be joined before the Server itself goes away.
        void shutdown() const;

    private:
        nlohmann::json handle_tools_call_sync(const nlohmann::json& params);
        void log_message(std::string_view message);

        config::Config config_;
        client::Client client_;
        cache::Cache cache_;
        ThreadPool pool_;
        Protocol protocol_;

        std::unique_ptr<httplib::Server> http_server_;
        std::mutex log_mutex_;
    };
} // namespace cppreference::server

#endif // CPPREFERENCE_SERVER_HPP
