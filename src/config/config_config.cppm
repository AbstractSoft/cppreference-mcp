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

#include <filesystem>
#include <string_view>

export module cppreference.config:config;

import :application_config;

// The accessors below name the section types, and reachability through
// :application_config's own imports is not something to lean on: the standard's
// rules about naming a type that is reachable but never imported are subtle enough
// that a compiler is entitled to disagree. Import what the interface names.
import :cache_config;
import :client_config;
import :content_config;
import :server_config;

namespace cppreference::config
{
    // Loads config.json into ApplicationConfig and validates every value it holds.
    //
    // The section structs are siblings in this module, in their own partitions --
    // cache_config, client_config, content_config, server_config, application_config
    // -- and each carries its own defaults as member initializers. A file overrides
    // only the keys it names; everything else keeps the value written on the struct.
    //
    // This partition names no type from the configuration library: how the document
    // is read is the implementation unit's business, so nothing that only asks a
    // Config for a value has to know the loader exists. The section types it returns
    // are a different matter — each imports the library to describe its own binding.
    // The directory holding this executable; empty when the platform call cannot
    // report it. It is the anchor for every file that belongs to the program rather
    // than to a caller: config.json is read from here and nowhere else, and a
    // relative path named inside that file resolves against it rather than against
    // the working directory, so the same binary opens the same cache and writes its
    // dumps to the same place however it happens to be launched. An absolute path is
    // taken as written.
    export std::filesystem::path executable_directory();

    export class Config
    {
    public:
        // Throws if the file is missing or unparseable: a path that was named
        // explicitly is a promise about that file, not a hint.
        explicit Config(std::string_view config_path);

        // No file. Every field keeps the default written on its section struct, and
        // the same bounds check runs, so a default that drifted out of range is
        // refused here as well.
        Config();

        ~Config() = default;
        Config(const Config&) = default;
        Config& operator=(const Config&) = default;
        Config(Config&&) = default;
        Config& operator=(Config&&) = default;

        [[nodiscard]] const CacheConfig& get_cache_config() const { return app_config_.cache; }
        [[nodiscard]] const ClientConfig& get_client_config() const { return app_config_.client; }
        [[nodiscard]] const ContentConfig& get_content_config() const { return app_config_.content; }
        [[nodiscard]] const ServerConfig& get_server_config() const { return app_config_.server; }

    private:
        ApplicationConfig app_config_;
    };
} // namespace cppreference::config
