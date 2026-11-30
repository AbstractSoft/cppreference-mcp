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

module;

#include <cstddef>
#include <tuple>

export module cppreference.config:server_config;

import configuration;

namespace cppreference::config
{
    // The initializers are the defaults; see CacheConfig for how the file
    // overwrites them one key at a time.
    export struct ServerConfig
    {
        size_t thread_pool_size = 10;
        unsigned int http_port = 8082;

        static constexpr auto fields()
        {
            return std::tuple{
                configuration::field{.name = "thread_pool_size", .ptr = &ServerConfig::thread_pool_size},
                configuration::field{.name = "http_port", .ptr = &ServerConfig::http_port}
            };
        }
    };
} // namespace cppreference::config
