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

#include <tuple>

export module cppreference.config:application_config;

import configuration;

import :cache_config;
import :client_config;
import :content_config;
import :server_config;

namespace cppreference::config
{
    // The whole document, as four sections. Held by value inside Config, so it is
    // either standing at the defaults the sections initialize themselves or the
    // result of the loader overwriting them.
    //
    // Config reads the four sections by name rather than binding this struct, so
    // fields() is here for a reader who wants the whole document in one call — the
    // library binds nested types through it, one section per key.
    export struct ApplicationConfig
    {
        CacheConfig cache;
        ClientConfig client;
        ContentConfig content;
        ServerConfig server;

        static constexpr auto fields()
        {
            return std::tuple{
                configuration::field{.name = "cache", .ptr = &ApplicationConfig::cache},
                configuration::field{.name = "client", .ptr = &ApplicationConfig::client},
                configuration::field{.name = "content", .ptr = &ApplicationConfig::content},
                configuration::field{.name = "server", .ptr = &ApplicationConfig::server}
            };
        }
    };
} // namespace cppreference::config
