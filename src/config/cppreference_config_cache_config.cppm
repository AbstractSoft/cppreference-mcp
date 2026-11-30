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

export module cppreference.config:cache_config;

import configuration;

namespace cppreference::config
{
    // Defaults for these fields live in the implementation unit, next to the bounds
    // they have to agree with; Config seeds them into the document before the read.
    //
    // The import above is here because fields() names the library's field
    // descriptor: binding a struct is the one thing the module interface cannot
    // hide. There is no base class to inherit for it any more — a type is bindable
    // when it has fields(), and nothing else.
    export struct CacheConfig
    {
        bool enabled;
        std::string path;
        size_t default_ttl_seconds;
        size_t max_size_mb;

        static constexpr auto fields()
        {
            return std::tuple{
                configuration::field{.name = "enabled", .ptr = &CacheConfig::enabled},
                configuration::field{.name = "path", .ptr = &CacheConfig::path},
                configuration::field{.name = "default_ttl_seconds", .ptr = &CacheConfig::default_ttl_seconds},
                configuration::field{.name = "max_size_mb", .ptr = &CacheConfig::max_size_mb}
            };
        }
    };
} // namespace cppreference::config
