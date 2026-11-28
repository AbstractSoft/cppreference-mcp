#include "sqlite_db.hpp"

#include <chrono>
#include <format>
#include <string>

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

        // Every exit path has to return the statement to its initial state: a
        // stepped-but-unreset statement keeps its transaction open and its bindings
        // in place, so the next call on it would read the wrong row.
        class StatementGuard
        {
        public:
            explicit StatementGuard(sqlite3_stmt* stmt)
                : stmt_{stmt}
            {
            }

            ~StatementGuard()
            {
                sqlite3_reset(stmt_);
                sqlite3_clear_bindings(stmt_);
            }

            StatementGuard(const StatementGuard&) = delete;
            StatementGuard& operator=(const StatementGuard&) = delete;
            StatementGuard(StatementGuard&&) = delete;
            StatementGuard& operator=(StatementGuard&&) = delete;

        private:
            sqlite3_stmt* stmt_;
        };

        // size_bytes() and row_count() are single-row, single-column counters that
        // bind nothing, so they share the step-read sequence.
        std::size_t read_counter(sqlite3_stmt* stmt, sqlite3* db, const std::string_view operation)
        {
            const StatementGuard guard{stmt};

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

    SqliteDb::SqliteDb(std::string_view path)
        : path_{std::string{path}}
    {
        init();
    }

    SqliteDb::~SqliteDb()
    {
        release();
    }

    void SqliteDb::release()
    {
        for (sqlite3_stmt* stmt : {stmt_get_, stmt_put_, stmt_evict_expired_, stmt_evict_oldest_,
                                   stmt_size_, stmt_row_count_})
        {
            if (stmt != nullptr)
            {
                sqlite3_finalize(stmt);
            }
        }

        stmt_get_ = nullptr;
        stmt_put_ = nullptr;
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

    void SqliteDb::init()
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

    // ── Queries ───────────────────────────────────────────────────────────────

    std::optional<std::string> SqliteDb::get(const std::string_view key) const
    {
        const StatementGuard guard{stmt_get_};

        bind_text(stmt_get_, 1, key, "get", db_);
        bind_int64(stmt_get_, 2, now_seconds(), "get", db_);

        const int code = sqlite3_step(stmt_get_);

        // No row, or a row whose TTL has passed, is an answer: the cache holds
        // nothing for that key. Only a real failure leaves this function.
        if (code == SQLITE_DONE)
        {
            return std::nullopt;
        }

        if (code != SQLITE_ROW)
        {
            fail("get", code, db_);
        }

        const char* text = reinterpret_cast<const char*>(sqlite3_column_text(stmt_get_, 0));
        if (text == nullptr)
        {
            // A row that claims to have content but reads back empty is corruption
            // or an out-of-memory in the conversion, never "absent": the WHERE
            // clause already excludes expired rows and the column is NOT NULL.
            fail("get", SQLITE_NOTFOUND, db_);
        }

        return std::string{text};
    }

    std::size_t SqliteDb::size_bytes() const
    {
        return read_counter(stmt_size_, db_, "size");
    }

    std::size_t SqliteDb::row_count() const
    {
        return read_counter(stmt_row_count_, db_, "row_count");
    }

    // ── Commands ──────────────────────────────────────────────────────────────

    void SqliteDb::put(const std::string_view key, const std::string_view value,
                       const int64_t ttl_seconds) const
    {
        const StatementGuard guard{stmt_put_};
        const int64_t expires_at = now_seconds() + ttl_seconds;

        bind_text(stmt_put_, 1, key, "put", db_);
        bind_text(stmt_put_, 2, value, "put", db_);
        bind_int64(stmt_put_, 3, expires_at, "put", db_);

        check_done(sqlite3_step(stmt_put_), "put", db_);
    }

    void SqliteDb::evict_expired() const
    {
        const StatementGuard guard{stmt_evict_expired_};

        bind_int64(stmt_evict_expired_, 1, now_seconds(), "evict_expired", db_);

        check_done(sqlite3_step(stmt_evict_expired_), "evict_expired", db_);
    }

    void SqliteDb::evict_oldest(const size_t count) const
    {
        const StatementGuard guard{stmt_evict_oldest_};

        bind_int64(stmt_evict_oldest_, 1, static_cast<int64_t>(count), "evict_oldest", db_);

        check_done(sqlite3_step(stmt_evict_oldest_), "evict_oldest", db_);
    }

    int64_t SqliteDb::now_seconds()
    {
        return current_timestamp();
    }
} // namespace cppreference::db
