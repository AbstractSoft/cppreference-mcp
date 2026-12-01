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

#include <stdexcept>
#include <string>
#include <string_view>

export module cppreference.config:config_error;

namespace cppreference::config
{
    // The configuration layer's error channel, and the only thing its commands throw.
    //
    // A value the bounds refuse is not a result to be inspected: there is no return
    // value a caller could drop on the floor, and no bool that reads as success when
    // nothing was loaded. Construction fails or the object is good, which is why
    // every accessor can hand back a reference without a validity question attached.
    //
    // A missing key is deliberately not one of these. A key the file does not name
    // keeps the default written on its section struct, because "absent" is what the
    // configuration means by "use the default" and not a failure.
    //
    // The reading failures the configuration dependency reports — a file that is not
    // there, a document that does not parse — arrive as configuration::error, that
    // library's own type, which derives from std::runtime_error as this does.
    // Wrapping it would discard the key path the library already names.
    export class ConfigError : public std::runtime_error
    {
    public:
        // The message is "<key> <detail>", so what an operator reads is the sentence
        // the bound wrote: "cache.max_size_mb must be between 1 and 1024".
        ConfigError(std::string_view key, std::string_view detail);

        // The full key path the file named, e.g. "client.timeout_seconds" — the line
        // of config.json to look at, without reading it out of the message.
        [[nodiscard]] const std::string& key() const noexcept { return key_; }

    private:
        std::string key_;
    };
} // namespace cppreference::config
