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
#include <string>
#include <tuple>

export module cppreference.config:client_config;

import configuration;

namespace cppreference::config
{
    // Defaults for these fields live in the implementation unit, next to the bounds
    // they have to agree with; Config seeds them into the document before the read.
    export struct ClientConfig
    {
        std::string base_url;
        size_t timeout_seconds;
        size_t rate_limit_retry_delay_ms;
        size_t max_retries;

        static constexpr auto fields()
        {
            return std::tuple{
                configuration::field{.name = "base_url", .ptr = &ClientConfig::base_url},
                configuration::field{.name = "timeout_seconds", .ptr = &ClientConfig::timeout_seconds},
                configuration::field{.name = "rate_limit_retry_delay_ms", .ptr = &ClientConfig::rate_limit_retry_delay_ms},
                configuration::field{.name = "max_retries", .ptr = &ClientConfig::max_retries}
            };
        }
    };
} // namespace cppreference::config
