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

// Module implementation unit for cppreference.config.
//
// This is where the document is read. The configuration library is imported in the
// module purview rather than the global module fragment because the loader names
// one of its types directly, and it is the only unit in the layer that does: an
// importer of cppreference.config sees section structs and never a JSON document.

module;

#include <cstddef>
#include <filesystem>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

module cppreference.config;

// Import what the unit names: ConfigError is thrown below, and reaching it through
// the primary's re-export would work but hides the dependency. db_impl.cpp writes
// the same line for :statement_guard, for the same reason.
import :config_error;

import configuration;

namespace cppreference::config
{

    std::filesystem::path executable_directory()
    {
#if defined(__APPLE__)
        char path[PATH_MAX];
        uint32_t size = sizeof(path);
        if (_NSGetExecutablePath(path, &size) == 0)
        {
            return std::filesystem::path{path}.parent_path();
        }
#elif defined(__linux__)
        const ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1);
        if (len != -1)
        {
            path[len] = '\0';
            return std::filesystem::path{path}.parent_path();
        }
#endif
        return {};
    }

    // Defined here rather than in the partition so the message is built once, the way
    // SqliteError's is: what `what()` says is the key path and the sentence the bound
    // wrote, which is the line of config.json the operator has to fix.
    ConfigError::ConfigError(const std::string_view key, const std::string_view detail)
        : std::runtime_error{std::format("{} {}", key, detail)}
        , key_{key}
    {
    }

    namespace
    {
        // The bounds a written value has to land in. The default for each field is
        // on its section struct; these describe the file instead, so the two are
        // read apart: the struct says what happens when a key is absent, this says
        // what a key is allowed to say.
        //
        // Bounds are size_t to match the fields: comparing a signed field against
        // an unsigned bound would convert the field and let an out-of-range value
        // through. Upper bounds are not optional either, and not only because they
        // are the only thing standing between a file and a TTL of a hundred years.
        // They used to be the sole defense against a negative number too: the
        // library read it as a signed integer and cast it into the unsigned field,
        // so -5 arrived as a huge size_t. It checks the fit against the target type
        // now, so a negative is refused on the read -- a lower bound on its own
        // would still accept every oversized positive.
        void require_range(const std::size_t value, const std::size_t min_value,
                           const std::size_t max_value, const std::string_view key)
        {
            if (value < min_value || value > max_value)
            {
                throw ConfigError(
                    key, std::format("must be between {} and {}", min_value, max_value));
            }
        }

        // Runs on the merged result, so it covers a value the file supplied and a
        // default that stood in for a key the file left out. Config() calls it too,
        // which is what checks the defaults themselves.
        void validate(const ApplicationConfig& cfg)
        {
            require_range(cfg.cache.default_ttl_seconds, 1, 86400, "cache.default_ttl_seconds");
            require_range(cfg.cache.max_size_mb, 1, 1024, "cache.max_size_mb");

            require_range(cfg.client.timeout_seconds, 1, 3600, "client.timeout_seconds");
            require_range(cfg.client.rate_limit_retry_delay_ms, 1, 60000,
                          "client.rate_limit_retry_delay_ms");
            // The floor of 1 means retries cannot be disabled from configuration.
            require_range(cfg.client.max_retries, 1, 10, "client.max_retries");

            require_range(cfg.server.thread_pool_size, 1, 256, "server.thread_pool_size");
            // Port 0 used to select stdio mode. That transport is gone, so this
            // floor is a privileged-port guard and 0 is rejected like any other
            // out-of-range value; see Server::run().
            require_range(cfg.server.http_port, 1024, 65535, "server.http_port");
        }

        // Start from the defaults the section structs carry and let the document
        // overwrite the fields it names. get<Section>() value-initializes the
        // section, so its initializers are already in place, and bind() skips a
        // member the document does not mention rather than zeroing it. A section
        // the file never mentions comes back as its default-constructed self.
        void load_and_validate(const configuration::configuration& cfg, ApplicationConfig& out)
        {
            out.cache = cfg.get<CacheConfig>("cache");
            out.client = cfg.get<ClientConfig>("client");
            out.content = cfg.get<ContentConfig>("content");
            out.server = cfg.get<ServerConfig>("server");

            validate(out);
        }
    } // namespace

    Config::Config(const std::string_view config_path)
    {
        // The path is read here, at construction: there is no lazy loading, so a
        // file that cannot be opened or parsed throws before anyone reads a value.
        configuration::configuration cfg{config_path};
        load_and_validate(cfg, app_config_);
    }

    Config::Config()
    {
        // No file: the structs' own initializers are the whole configuration. The
        // bounds check still runs, so a default that drifted out of its range fails
        // here instead of reaching the server.
        validate(app_config_);
    }
} // namespace cppreference::config
