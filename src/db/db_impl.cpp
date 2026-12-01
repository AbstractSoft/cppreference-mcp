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

// Module implementation unit for cppreference.db.
//
// This is the one translation unit in the layer that includes sqlite3.h. The
// handle and the prepared statements are members of SqliteDb::impl, defined here,
// so no sqlite type reaches the module interface -- an importer of
// cppreference.db compiles without the C library on its include path.

module;

#include <sqlite3.h>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

module cppreference.db;

import :statement_guard;

namespace cppreference::db
{
    SqliteError::SqliteError(const std::string_view operation, const int code,
                             const std::string_view detail)
        : std::runtime_error{std::format("{} failed (sqlite code {}): {}", operation, code, detail)}
        , operation_{std::string{operation}}
        , code_{code}
    {
    }

    namespace
    {
        using namespace std::chrono;

        int64_t current_timestamp()
        {
            return duration_cast<seconds>(
                system_clock::now().time_since_epoch()
            ).count();
        }

        // The single exit for "this did not work". The handle is asked for its own
        // explanation when it exists, because that is more specific than the
        // generic wording for the code alone.
        [[noreturn]] void fail(const std::string_view operation, const int code, sqlite3* db)
        {
            if (db != nullptr)
            {
                throw SqliteError(operation, code, sqlite3_errmsg(db));
            }

            throw SqliteError(operation, code, sqlite3_errstr(code));
        }

        void check(const int code, const std::string_view operation, sqlite3* db)
        {
            if (code != SQLITE_OK)
            {
                fail(operation, code, db);
            }
        }

        // A command has finished when the statement is done. Anything else --
        // SQLITE_CONSTRAINT, SQLITE_READONLY, SQLITE_FULL -- is a failure to do the
        // work, not a result.
        void check_done(const int code, const std::string_view operation, sqlite3* db)
        {
            if (code != SQLITE_DONE && code != SQLITE_OK)
            {
                fail(operation, code, db);
            }
        }

        // A failed bind leaves the parameter NULL or at the previous call's value,
        // so stepping on would write or read a row nobody asked about. The
        // parameter index is named in the operation because "put: bind parameter 2"
        // is the difference between a bad key and a bad body.
        void bind_text(sqlite3_stmt* stmt, const int index, const std::string_view value,
                       const std::string_view operation, sqlite3* db)
        {
            // sqlite3_bind_text takes its length as an int, so a value larger than
            // that narrows to a prefix while the cache key still claims the whole
            // page -- a silent wrong answer rather than a visible failure. The bytes
            // come from a page body off the network, so the bound is stated instead
            // of assumed. Debug-time only, and a page would have to be over 2 GiB to
            // reach it.
            assert(value.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max()));

            const int code = sqlite3_bind_text(stmt, index, value.data(),
                                               static_cast<int>(value.size()), SQLITE_TRANSIENT);
            if (code != SQLITE_OK)
            {
                fail(std::format("{}: bind parameter {}", operation, index), code, db);
            }
        }

        void bind_int64(sqlite3_stmt* stmt, const int index, const int64_t value,
                        const std::string_view operation, sqlite3* db)
        {
            const int code = sqlite3_bind_int64(stmt, index, value);
            if (code != SQLITE_OK)
            {
                fail(std::format("{}: bind parameter {}", operation, index), code, db);
            }
        }

        // size_bytes() and row_count() are single-row, single-column counters that
        // bind nothing, so they share the step-read sequence.
        std::size_t read_counter(sqlite3_stmt* stmt, sqlite3* db, const std::string_view operation)
        {
            const detail::StatementGuard guard{stmt};

            const int code = sqlite3_step(stmt);
            if (code != SQLITE_ROW)
            {
                fail(operation, code, db);
            }

            // The column value is only valid until the guard resets the statement,
            // so it is converted while still live.
            return static_cast<std::size_t>(sqlite3_column_int64(stmt, 0));
        }
    } // namespace

    // The resources themselves. Everything sqlite is named here and nowhere else,
    // which is what keeps the interface clean of the C library.
    struct SqliteDb::impl
    {
        explicit impl(const std::string_view path)
            : path_{std::string{path}}
        {
            init();
        }

        ~impl()
        {
            release();
        }

        impl(const impl&) = delete;
        impl& operator=(const impl&) = delete;
        impl(impl&&) = delete;
        impl& operator=(impl&&) = delete;

        void init();
        // Releases what was opened so far. Called from ~impl and from init()'s
        // error path, because a throw from a constructor never runs a destructor.
        void release();

        std::string path_;
        sqlite3* db_ = nullptr;
        sqlite3_stmt* stmt_get_ = nullptr;
        sqlite3_stmt* stmt_put_ = nullptr;
        sqlite3_stmt* stmt_get_meta_ = nullptr;
        sqlite3_stmt* stmt_put_meta_ = nullptr;
        sqlite3_stmt* stmt_clear_ = nullptr;
        sqlite3_stmt* stmt_evict_expired_ = nullptr;
        sqlite3_stmt* stmt_evict_oldest_ = nullptr;
        sqlite3_stmt* stmt_size_ = nullptr;
        sqlite3_stmt* stmt_row_count_ = nullptr;
    };

    void SqliteDb::impl::release()
    {
        for (sqlite3_stmt* stmt : {stmt_get_, stmt_put_, stmt_get_meta_, stmt_put_meta_, stmt_clear_,
                                   stmt_evict_expired_, stmt_evict_oldest_, stmt_size_, stmt_row_count_})
        {
            if (stmt != nullptr)
            {
                sqlite3_finalize(stmt);
            }
        }

        stmt_get_ = nullptr;
        stmt_put_ = nullptr;
        stmt_get_meta_ = nullptr;
        stmt_put_meta_ = nullptr;
        stmt_clear_ = nullptr;
        stmt_evict_expired_ = nullptr;
        stmt_evict_oldest_ = nullptr;
        stmt_size_ = nullptr;
        stmt_row_count_ = nullptr;

        if (db_ != nullptr)
        {
            // The statements are finalized above, so this is the SQLITE_OK case.
            // There is no useful response to a failure from here: a destructor has
            // to stay noexcept, and nothing owns the file after this object dies.
            (void)sqlite3_close(db_);
            db_ = nullptr;
        }
    }

    void SqliteDb::impl::init()
    {
        // A throw from a constructor never runs the destructor, so anything this
        // sequence opened before the failure has to be released here:
        // sqlite3_open_v2 hands back an allocated handle even while reporting
        // failure, and every statement prepared before a failing prepare would
        // otherwise leak.
        try
        {
            const int opened = sqlite3_open_v2(path_.c_str(), &db_,
                                               SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE |
                                               SQLITE_OPEN_FULLMUTEX,
                                               nullptr);
            if (opened != SQLITE_OK)
            {
                fail("open", opened, db_);
            }

            check(sqlite3_exec(db_, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr),
                  "set WAL journal mode", db_);

            check(sqlite3_exec(db_,
                               "CREATE TABLE IF NOT EXISTS cache ("
                               "  key TEXT PRIMARY KEY,"
                               "  content TEXT NOT NULL,"
                               "  expires_at INTEGER NOT NULL"
                               ");",
                               nullptr, nullptr, nullptr),
                  "create cache table", db_);

            check(sqlite3_exec(db_,
                               "CREATE TABLE IF NOT EXISTS meta ("
                               "  key TEXT PRIMARY KEY,"
                               "  value TEXT NOT NULL"
                               ");",
                               nullptr, nullptr, nullptr),
                  "create meta table", db_);

            struct Preparation
            {
                const char* operation;
                const char* sql;
                sqlite3_stmt** out;
            };

            const Preparation preparations[] = {
                {"prepare get", "SELECT content FROM cache WHERE key = ? AND expires_at > ?",
                 &stmt_get_},
                {"prepare put", "INSERT OR REPLACE INTO cache (key, content, expires_at) VALUES (?, ?, ?)",
                 &stmt_put_},
                {"prepare get_meta", "SELECT value FROM meta WHERE key = ?", &stmt_get_meta_},
                {"prepare put_meta", "INSERT OR REPLACE INTO meta (key, value) VALUES (?, ?)",
                 &stmt_put_meta_},
                {"prepare clear", "DELETE FROM cache", &stmt_clear_},
                {"prepare evict_expired", "DELETE FROM cache WHERE expires_at <= ?", &stmt_evict_expired_},
                {"prepare evict_oldest",
                 "DELETE FROM cache WHERE rowid IN (SELECT rowid FROM cache ORDER BY expires_at ASC LIMIT ?)",
                 &stmt_evict_oldest_},
                {"prepare size", "SELECT page_count * page_size FROM pragma_page_count(), pragma_page_size()",
                 &stmt_size_},
                {"prepare row_count", "SELECT COUNT(*) FROM cache", &stmt_row_count_}
            };

            for (const auto& preparation : preparations)
            {
                check(sqlite3_prepare_v2(db_, preparation.sql, -1, preparation.out, nullptr),
                      preparation.operation, db_);
            }
        }
        catch (...)
        {
            release();
            throw;
        }
    }

    SqliteDb::SqliteDb(const std::string_view path)
        : impl_{std::make_unique<impl>(path)}
    {
    }

    // Defined here rather than defaulted in the interface: destroying a
    // unique_ptr needs impl to be a complete type, and the interface keeps it
    // forward-declared on purpose.
    SqliteDb::~SqliteDb() = default;

    // ── Queries ───────────────────────────────────────────────────────────────

    std::optional<std::string> SqliteDb::get(const std::string_view key) const
    {
        impl& store = *impl_;
        const detail::StatementGuard guard{store.stmt_get_};

        bind_text(store.stmt_get_, 1, key, "get", store.db_);
        bind_int64(store.stmt_get_, 2, current_timestamp(), "get", store.db_);

        const int code = sqlite3_step(store.stmt_get_);

        // No row, or a row whose TTL has passed, is an answer: the cache holds
        // nothing for that key. Only a real failure leaves this function.
        if (code == SQLITE_DONE)
        {
            return std::nullopt;
        }

        if (code != SQLITE_ROW)
        {
            fail("get", code, store.db_);
        }

        const char* text = reinterpret_cast<const char*>(sqlite3_column_text(store.stmt_get_, 0));
        if (text == nullptr)
        {
            // A row that claims to have content but reads back empty is corruption
            // or an out-of-memory in the conversion, never "absent": the WHERE
            // clause already excludes expired rows and the column is NOT NULL.
            fail("get", SQLITE_NOTFOUND, store.db_);
        }

        return std::string{text};
    }

    std::size_t SqliteDb::size_bytes() const
    {
        impl& store = *impl_;
        return read_counter(store.stmt_size_, store.db_, "size");
    }

    std::size_t SqliteDb::row_count() const
    {
        impl& store = *impl_;
        return read_counter(store.stmt_row_count_, store.db_, "row_count");
    }

    std::optional<std::string> SqliteDb::get_meta(const std::string_view key) const
    {
        impl& store = *impl_;
        const detail::StatementGuard guard{store.stmt_get_meta_};

        bind_text(store.stmt_get_meta_, 1, key, "get_meta", store.db_);

        const int code = sqlite3_step(store.stmt_get_meta_);

        // A key the store has never recorded is absent, not broken: the first run
        // over an existing database file is exactly that case.
        if (code == SQLITE_DONE)
        {
            return std::nullopt;
        }

        if (code != SQLITE_ROW)
        {
            fail("get_meta", code, store.db_);
        }

        const char* text = reinterpret_cast<const char*>(sqlite3_column_text(store.stmt_get_meta_, 0));
        if (text == nullptr)
        {
            fail("get_meta", SQLITE_NOTFOUND, store.db_);
        }

        return std::string{text};
    }

    // ── Commands ──────────────────────────────────────────────────────────────

    void SqliteDb::put(const std::string_view key, const std::string_view value,
                       const int64_t ttl_seconds) const
    {
        impl& store = *impl_;
        const detail::StatementGuard guard{store.stmt_put_};
        const int64_t expires_at = current_timestamp() + ttl_seconds;

        bind_text(store.stmt_put_, 1, key, "put", store.db_);
        bind_text(store.stmt_put_, 2, value, "put", store.db_);
        bind_int64(store.stmt_put_, 3, expires_at, "put", store.db_);

        check_done(sqlite3_step(store.stmt_put_), "put", store.db_);
    }

    void SqliteDb::put_meta(const std::string_view key, const std::string_view value) const
    {
        impl& store = *impl_;
        const detail::StatementGuard guard{store.stmt_put_meta_};

        bind_text(store.stmt_put_meta_, 1, key, "put_meta", store.db_);
        bind_text(store.stmt_put_meta_, 2, value, "put_meta", store.db_);

        check_done(sqlite3_step(store.stmt_put_meta_), "put_meta", store.db_);
    }

    void SqliteDb::clear() const
    {
        impl& store = *impl_;
        const detail::StatementGuard guard{store.stmt_clear_};

        check_done(sqlite3_step(store.stmt_clear_), "clear", store.db_);
    }

    void SqliteDb::vacuum() const
    {
        impl& store = *impl_;

        // Executed rather than prepared: VACUUM is a statement that cannot run inside
        // a transaction and cannot be stepped, so the one-call form is the only
        // correct shape. Every command here commits on its own, and this one runs
        // from Cache's constructor, before any reader can hold the object.
        check(sqlite3_exec(store.db_, "VACUUM", nullptr, nullptr, nullptr), "vacuum", store.db_);
    }

    void SqliteDb::evict_expired() const
    {
        impl& store = *impl_;
        const detail::StatementGuard guard{store.stmt_evict_expired_};

        bind_int64(store.stmt_evict_expired_, 1, current_timestamp(), "evict_expired", store.db_);

        check_done(sqlite3_step(store.stmt_evict_expired_), "evict_expired", store.db_);
    }

    void SqliteDb::evict_oldest(const size_t count) const
    {
        impl& store = *impl_;
        const detail::StatementGuard guard{store.stmt_evict_oldest_};

        bind_int64(store.stmt_evict_oldest_, 1, static_cast<int64_t>(count), "evict_oldest", store.db_);

        check_done(sqlite3_step(store.stmt_evict_oldest_), "evict_oldest", store.db_);
    }
} // namespace cppreference::db
