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
    // Command Query Separation, and it is the interface's whole shape: the queries
    // return something and change nothing, the commands change something and return
    // nothing. There is no bool anywhere to ignore, so a failed write cannot pass
    // for a successful one.
    //
    // Methods are const because this class is a handle: the handle does not change
    // when a row is written. It is now a handle over one pointer rather than over
    // eight, because a module interface cannot name a type that its importer cannot
    // see, and sqlite3* / sqlite3_stmt* belong to the C library. Everything the
    // handle points at -- the database, the WAL pragma, the nine prepared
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

        // The meta table holds facts about the store itself rather than cached
        // pages. Its one reader today records which converter wrote the rows, so a
        // store written by an older build can be recognised instead of served.
        [[nodiscard]] std::optional<std::string> get_meta(std::string_view key) const;

        // ── Commands ──────────────────────────────────────────────────────────
        void put(std::string_view key, std::string_view value, std::int64_t ttl_seconds) const;
        void put_meta(std::string_view key, std::string_view value) const;
        void evict_expired() const;
        void evict_oldest(std::size_t count) const;

        // Drops every cached page and nothing else: the meta rows survive, because
        // they describe the store rather than its contents.
        void clear() const;

        // Hands the free pages back. A DELETE moves pages to the freelist and leaves
        // `page_count` where it was, and `size_bytes()` is `page_count * page_size`,
        // so a store that has just been emptied still reports its old size to every
        // later query. This is the one command that makes it small again, and it
        // belongs at startup: it rewrites the database, so no reader may be mid-step.
        void vacuum() const;

    private:
        // The SQLite resources, and the only place that names them.
        struct impl;

        std::unique_ptr<impl> impl_;
    };
} // namespace cppreference::db
