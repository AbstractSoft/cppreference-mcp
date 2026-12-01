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
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

export module cppreference.db:sqlite_db;

namespace cppreference::db
{
    // Command Query Separation, and it is the interface's whole shape: the three
    // queries return something and change nothing, the three commands change
    // something and return nothing. There is no bool anywhere to ignore, so a
    // failed write cannot pass for a successful one.
    //
    // Methods are const because this class is a handle: the handle does not change
    // when a row is written. It is now a handle over one pointer rather than over
    // eight, because a module interface cannot name a type that its importer cannot
    // see, and sqlite3* / sqlite3_stmt* belong to the C library. Everything the
    // handle points at -- the database, the WAL pragma, the seven prepared
    // statements -- lives in impl, in the implementation unit, where sqlite3.h is
    // included and the pointers are allowed to exist.
    //
    // That costs a destructor definition outside the interface: ~SqliteDb is
    // declared here and defined where impl is complete, which is the one thing a
    // unique_ptr to an incomplete type insists on.
    export class SqliteDb
    {
    public:
        // Opens the database, applies the WAL pragma, creates the schema and
        // prepares every statement. Throws SqliteError if any of that fails, and
        // releases whatever it managed to open before doing so.
        explicit SqliteDb(std::string_view path);
        ~SqliteDb();
        SqliteDb(const SqliteDb&) = delete;
        SqliteDb& operator=(const SqliteDb&) = delete;
        SqliteDb(SqliteDb&&) = delete;
        SqliteDb& operator=(SqliteDb&&) = delete;

        // ── Queries ───────────────────────────────────────────────────────────
        [[nodiscard]] std::optional<std::string> get(std::string_view key) const;
        [[nodiscard]] std::size_t size_bytes() const;
        [[nodiscard]] std::size_t row_count() const;

        // ── Commands ──────────────────────────────────────────────────────────
        void put(std::string_view key, std::string_view value, std::int64_t ttl_seconds) const;
        void evict_expired() const;
        void evict_oldest(std::size_t count) const;

    private:
        // The SQLite resources, and the only place that names them.
        struct impl;

        std::unique_ptr<impl> impl_;
    };
} // namespace cppreference::db
