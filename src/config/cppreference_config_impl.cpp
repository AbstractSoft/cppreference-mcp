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

#include <array>
#include <cstddef>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>

module cppreference.config;

import configuration;

namespace cppreference::config
{
    namespace
    {
        // One row per validated numeric setting. The type's comment carries why a
        // setting's default and its bounds are one record; the rows below only
        // state the values.
        constexpr std::array<NumericSetting, 7> numeric_settings = {
            {
                {.key = "cache.default_ttl_seconds", .default_value = 300, .min_value = 1, .max_value = 86400},
                {.key = "cache.max_size_mb", .default_value = 50, .min_value = 1, .max_value = 1024},
                {.key = "client.timeout_seconds", .default_value = 10, .min_value = 1, .max_value = 3600},
                {.key = "client.rate_limit_retry_delay_ms", .default_value = 1000, .min_value = 1, .max_value = 60000},
                // The floor of 1 means retries cannot be disabled from configuration.
                {.key = "client.max_retries", .default_value = 3, .min_value = 1, .max_value = 10},
                {.key = "server.thread_pool_size", .default_value = 10, .min_value = 1, .max_value = 256},
                // Port 0 used to select stdio mode. That transport is gone, so this
                // floor is a privileged-port guard and 0 is rejected like any other
                // out-of-range value; see Server::run().
                {.key = "server.http_port", .default_value = 8082, .min_value = 1024, .max_value = 65535}
            }
        };

        // Defaults for the settings nothing validates. They sit with the table
        // above so that every value a missing key can take is written down in
        // one place, in this file, and nowhere on the config structs.
        constexpr bool default_cache_enabled = true;
        constexpr const char* default_cache_path = "./cache.db";
        constexpr const char* default_base_url = "https://en.cppreference.com";
        constexpr bool default_dump_files = false;

        // Same argument the static_asserts used to make, but over the table, so
        // a new row cannot arrive without its default being checked against its
        // own range.
        consteval bool every_default_within_its_range()
        {
            for (const auto& setting : numeric_settings)
            {
                if (setting.default_value < setting.min_value || setting.default_value > setting.max_value)
                {
                    return false;
                }
            }
            return true;
        }

        static_assert(every_default_within_its_range(), "a config default is outside its own range");

        void require_range(const size_t value, const size_t min_value, const size_t max_value,
                           const std::string_view field)
        {
            if (value < min_value || value > max_value)
            {
                throw std::runtime_error(
                    std::format("{} must be between {} and {}", field, min_value, max_value));
            }
        }

        // The library leaves an absent key at whatever the object already holds,
        // and a read starts from a freshly constructed one: get<T>() binds into a
        // value-initialised T, so an absent field keeps zero, false or empty
        // rather than a default. Seeding the document is what makes that "whatever"
        // the intended default instead: the file wins wherever it speaks, and a
        // default fills only what it left out. A missing section is created too, so
        // a file that says nothing about "cache" still starts — set() builds the
        // intermediate objects the key path needs.
        //
        // A template because configuration::configuration::set() is one, constrained
        // by the library's storable concept: forwarding the value's type is what lets
        // a bool, a size_t and a const char* each reach the overload that stores
        // them. nlohmann::json stays out of this file entirely — the library has no
        // JSON type in its interface, so it could not be named here if we wanted it.
        template <typename T>
        void set_if_absent(configuration::configuration& cfg, const std::string_view key,
                           const T& value)
        {
            if (!cfg.has(key))
            {
                cfg.set(key, value);
            }
        }

        void apply_defaults(configuration::configuration& cfg)
        {
            set_if_absent(cfg, "cache.enabled", default_cache_enabled);
            set_if_absent(cfg, "cache.path", default_cache_path);
            set_if_absent(cfg, "client.base_url", default_base_url);
            set_if_absent(cfg, "content.dump_files", default_dump_files);

            for (const auto& setting : numeric_settings)
            {
                set_if_absent(cfg, setting.key, setting.default_value);
            }
        }

        void apply_ranges(const configuration::configuration& cfg)
        {
            for (const auto& setting : numeric_settings)
            {
                // Read under the key rather than out of the config struct: the
                // table speaks key paths, and after apply_defaults() every row
                // has a value to read. The struct read runs first, so a value of
                // the wrong type is still reported against its field name.
                require_range(cfg.get<size_t>(setting.key), setting.min_value, setting.max_value,
                              setting.key);
            }
        }

        // Shared by both Config constructors once a document exists: read the four
        // sections, then validate every value the read produced. A free function
        // rather than a private member, so that the interface never names the
        // configuration library at all.
        void load_and_validate(const configuration::configuration& cfg, ApplicationConfig& out)
        {
            out.cache = cfg.get<CacheConfig>("cache");
            out.client = cfg.get<ClientConfig>("client");
            out.content = cfg.get<ContentConfig>("content");
            out.server = cfg.get<ServerConfig>("server");

            apply_ranges(cfg);
        }
    } // namespace

    Config::Config(const std::string_view config_path)
    {
        // The path is read here, at construction: there is no lazy loading, so a
        // file that cannot be opened or parsed throws before anyone reads a value.
        configuration::configuration cfg{config_path};
        apply_defaults(cfg);
        load_and_validate(cfg, app_config_);
    }

    Config::Config(const DefaultsOnly)
    {
        // Default-constructed: an empty document, which apply_defaults() fills
        // completely. Nothing is read from disk, so a missing file cannot fail
        // here the way a named path can.
        configuration::configuration cfg;
        apply_defaults(cfg);
        load_and_validate(cfg, app_config_);
    }
} // namespace cppreference::config
