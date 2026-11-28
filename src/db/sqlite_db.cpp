#include "sqlite_db.hpp"
#include <chrono>
#include <sstream>
#include <stdexcept>

namespace cppreference::db
{
    namespace
    {
        using namespace std::chrono;

        int64_t current_timestamp()
        {
            return duration_cast<seconds>(
                system_clock::now().time_since_epoch()
            ).count();
        }

        // Every exit path has to return the statement to its initial state: a
        // stepped-but-unreset statement keeps its transaction open and its
        // bindings in place, so the next call on it would read the wrong row.
        // The guard makes that true for an early return after a failed bind too.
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

        // size_bytes() and row_count() are single-row, single-column counters
        // that bind nothing, so they share the step-read-reset sequence.
        std::size_t read_counter(sqlite3_stmt* stmt)
        {
            const StatementGuard guard{stmt};

            // The column value is only valid until the guard resets the
            // statement, so it is converted while still live.
            return sqlite3_step(stmt) == SQLITE_ROW
                       ? static_cast<std::size_t>(sqlite3_column_int64(stmt, 0))
                       : 0u;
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
        for (sqlite3_stmt* stmt : {stmt_get_, stmt_put_, stmt_remove_, stmt_evict_expired_,
                                   stmt_evict_oldest_, stmt_size_, stmt_row_count_})
        {
            if (stmt != nullptr)
            {
                sqlite3_finalize(stmt);
            }
        }

        stmt_get_ = nullptr;
        stmt_put_ = nullptr;
        stmt_remove_ = nullptr;
        stmt_evict_expired_ = nullptr;
        stmt_evict_oldest_ = nullptr;
        stmt_size_ = nullptr;
        stmt_row_count_ = nullptr;

        if (db_ != nullptr)
        {
            // The statements are finalized above, so this is the SQLITE_OK case;
            // a failure here has no useful response from a destructor, which must
            // stay noexcept.
            (void)sqlite3_close(db_);
            db_ = nullptr;
        }
    }

    void SqliteDb::init()
    {
        // A throw from a constructor never runs the destructor, so anything this
        // sequence opened before the failure has to be released here:
        // sqlite3_open_v2 hands back an allocated handle even when it reports
        // failure, and every statement prepared before a failing prepare would
        // otherwise leak.
        try
        {
            int result = sqlite3_open_v2(path_.c_str(), &db_,
                                         SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                                         nullptr);
            if (result != SQLITE_OK)
            {
                throw std::runtime_error(std::string{"Cannot open SQLite database: "} + sqlite3_errmsg(db_));
            }

            result = sqlite3_exec(db_, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
            if (result != SQLITE_OK)
            {
                throw std::runtime_error(std::string{"Failed to set WAL mode: "} + sqlite3_errmsg(db_));
            }

            result = sqlite3_exec(db_,
                                  "CREATE TABLE IF NOT EXISTS cache ("
                                  "  key TEXT PRIMARY KEY,"
                                  "  content TEXT NOT NULL,"
                                  "  expires_at INTEGER NOT NULL"
                                  ");",
                                  nullptr, nullptr, nullptr);
            if (result != SQLITE_OK)
            {
                throw std::runtime_error(std::string{"Failed to create cache table: "} + sqlite3_errmsg(db_));
            }

            const char* sql_get = "SELECT content FROM cache WHERE key = ? AND expires_at > ?";
            result = sqlite3_prepare_v2(db_, sql_get, -1, &stmt_get_, nullptr);
            if (result != SQLITE_OK)
            {
                throw std::runtime_error(std::string{"Failed to prepare get statement: "} + sqlite3_errmsg(db_));
            }

            const char* sql_put = "INSERT OR REPLACE INTO cache (key, content, expires_at) VALUES (?, ?, ?)";
            result = sqlite3_prepare_v2(db_, sql_put, -1, &stmt_put_, nullptr);
            if (result != SQLITE_OK)
            {
                throw std::runtime_error(std::string{"Failed to prepare put statement: "} + sqlite3_errmsg(db_));
            }

            const char* sql_remove = "DELETE FROM cache WHERE key = ?";
            result = sqlite3_prepare_v2(db_, sql_remove, -1, &stmt_remove_, nullptr);
            if (result != SQLITE_OK)
            {
                throw std::runtime_error(std::string{"Failed to prepare remove statement: "} + sqlite3_errmsg(db_));
            }

            const char* sql_evict_expired = "DELETE FROM cache WHERE expires_at <= ?";
            result = sqlite3_prepare_v2(db_, sql_evict_expired, -1, &stmt_evict_expired_, nullptr);
            if (result != SQLITE_OK)
            {
                throw std::runtime_error(std::string{"Failed to prepare evict_expired statement: "} + sqlite3_errmsg(db_));
            }

            const char* sql_evict_oldest =
                "DELETE FROM cache WHERE rowid IN (SELECT rowid FROM cache ORDER BY expires_at ASC LIMIT ?)";
            result = sqlite3_prepare_v2(db_, sql_evict_oldest, -1, &stmt_evict_oldest_, nullptr);
            if (result != SQLITE_OK)
            {
                throw std::runtime_error(std::string{"Failed to prepare evict_oldest statement: "} + sqlite3_errmsg(db_));
            }

            const char* sql_size = "SELECT page_count * page_size FROM pragma_page_count(), pragma_page_size()";
            result = sqlite3_prepare_v2(db_, sql_size, -1, &stmt_size_, nullptr);
            if (result != SQLITE_OK)
            {
                throw std::runtime_error(std::string{"Failed to prepare size statement: "} + sqlite3_errmsg(db_));
            }

            const char* sql_row_count = "SELECT COUNT(*) FROM cache";
            result = sqlite3_prepare_v2(db_, sql_row_count, -1, &stmt_row_count_, nullptr);
            if (result != SQLITE_OK)
            {
                throw std::runtime_error(std::string{"Failed to prepare row_count statement: "} + sqlite3_errmsg(db_));
            }
        }
        catch (...)
        {
            release();
            throw;
        }
    }

    std::optional<std::string> SqliteDb::get(const std::string_view key) const
    {
        const StatementGuard guard{stmt_get_};

        // A failed bind leaves the parameter NULL or at the previous call's
        // value, so stepping on would answer for a key nobody asked about.
        if (sqlite3_bind_text(stmt_get_, 1, key.data(), static_cast<int>(key.size()), SQLITE_TRANSIENT) !=
            SQLITE_OK || sqlite3_bind_int64(stmt_get_, 2, now_seconds()) != SQLITE_OK)
        {
            return std::nullopt;
        }

        const int result = sqlite3_step(stmt_get_);

        std::optional<std::string> content;
        if (result == SQLITE_ROW)
        {
            if (const char* text = reinterpret_cast<const char*>(sqlite3_column_text(stmt_get_, 0));
                text != nullptr)
            {
                content = std::string{text};
            }
        }

        return content;
    }

    bool SqliteDb::put(const std::string_view key, const std::string_view value, const int64_t ttl_seconds) const
    {
        const StatementGuard guard{stmt_put_};
        const int64_t expires_at = now_seconds() + ttl_seconds;

        if (sqlite3_bind_text(stmt_put_, 1, key.data(), static_cast<int>(key.size()), SQLITE_TRANSIENT) !=
            SQLITE_OK || sqlite3_bind_text(stmt_put_, 2, value.data(), static_cast<int>(value.size()),
                                           SQLITE_TRANSIENT) != SQLITE_OK ||
            sqlite3_bind_int64(stmt_put_, 3, expires_at) != SQLITE_OK)
        {
            return false;
        }

        const int result = sqlite3_step(stmt_put_);

        return (result == SQLITE_OK) || (result == SQLITE_DONE);
    }

    bool SqliteDb::remove(const std::string_view key) const
    {
        const StatementGuard guard{stmt_remove_};

        if (sqlite3_bind_text(stmt_remove_, 1, key.data(), static_cast<int>(key.size()),
                              SQLITE_TRANSIENT) != SQLITE_OK)
        {
            return false;
        }

        const int result = sqlite3_step(stmt_remove_);

        return (result == SQLITE_OK) || (result == SQLITE_DONE);
    }

    bool SqliteDb::evict_expired() const
    {
        const StatementGuard guard{stmt_evict_expired_};

        if (sqlite3_bind_int64(stmt_evict_expired_, 1, now_seconds()) != SQLITE_OK)
        {
            return false;
        }

        const int result = sqlite3_step(stmt_evict_expired_);

        return (result == SQLITE_OK) || (result == SQLITE_DONE);
    }

    bool SqliteDb::evict_oldest(const size_t count) const
    {
        const StatementGuard guard{stmt_evict_oldest_};

        if (sqlite3_bind_int64(stmt_evict_oldest_, 1, static_cast<int64_t>(count)) != SQLITE_OK)
        {
            return false;
        }

        const int result = sqlite3_step(stmt_evict_oldest_);

        return (result == SQLITE_OK) || (result == SQLITE_DONE);
    }

    bool SqliteDb::checkpoint() const
    {
        // The page counts answer "how much WAL is left"; no caller acts on that
        // today, so they stay local to the call.
        int log_pages = 0;
        int checkpointed_pages = 0;

        return sqlite3_wal_checkpoint_v2(db_, "main", SQLITE_CHECKPOINT_PASSIVE, &log_pages,
                                         &checkpointed_pages) == SQLITE_OK;
    }

    std::size_t SqliteDb::size_bytes() const
    {
        return read_counter(stmt_size_);
    }

    std::size_t SqliteDb::row_count() const
    {
        return read_counter(stmt_row_count_);
    }

    int64_t SqliteDb::now_seconds()
    {
        return current_timestamp();
    }
} // namespace cppreference::db
