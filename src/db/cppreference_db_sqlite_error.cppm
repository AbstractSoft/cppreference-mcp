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

export module cppreference.db:sqlite_error;

namespace cppreference::db
{
    // The SQLite layer's error channel. A command that could not do its work
    // throws this; it names the operation, carries the sqlite3 result code, and
    // quotes sqlite3's own explanation.
    //
    // Absence is deliberately not represented here. A lookup that found no row
    // answers with std::nullopt, because "nothing stored" is a result and not a
    // failure; conflating the two would leave a caller unable to tell a cache
    // miss from a broken store.
    //
    // The result code is a plain int, not an sqlite3 type: this partition is part
    // of the module interface, and an interface cannot name a type that only the
    // C library knows. Callers compare it against the SQLITE_ constants they get
    // from sqlite3.h themselves, if they look at all.
    export class SqliteError : public std::runtime_error
    {
    public:
        SqliteError(std::string_view operation, int code, std::string_view detail);

        // The operation that failed, e.g. "prepare put" or "get: bind parameter 1".
        [[nodiscard]] const std::string& operation() const noexcept { return operation_; }

        // sqlite3 result code, e.g. SQLITE_READONLY or SQLITE_CONSTRAINT.
        [[nodiscard]] int code() const noexcept { return code_; }

    private:
        std::string operation_;
        int code_;
    };
} // namespace cppreference::db
