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
    } // namespace

    SqliteDb::SqliteDb(std::string_view path)
        : path_{std::string{path}}
    {
        init();
    }

    SqliteDb::~SqliteDb()
    {
        if (stmt_get_)
        {
            sqlite3_finalize(stmt_get_);
        }
        if (stmt_put_)
        {
            sqlite3_finalize(stmt_put_);
        }
        if (stmt_remove_)
        {
            sqlite3_finalize(stmt_remove_);
        }
        if (stmt_evict_expired_)
        {
            sqlite3_finalize(stmt_evict_expired_);
        }
        if (stmt_evict_oldest_)
        {
            sqlite3_finalize(stmt_evict_oldest_);
        }
        if (stmt_size_)
        {
            sqlite3_finalize(stmt_size_);
        }
        if (stmt_row_count_)
        {
            sqlite3_finalize(stmt_row_count_);
        }
        if (db_)
        {
            sqlite3_close(db_);
        }
    }

    void SqliteDb::init()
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

    std::optional<std::string> SqliteDb::get(const std::string_view key) const
    {
        const int64_t now = now_seconds();

        sqlite3_bind_text(stmt_get_, 1, key.data(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt_get_, 2, now);

        const int result = sqlite3_step(stmt_get_);

        // The column pointer is only valid until the statement is reset, so
        // copy the value out before resetting.
        std::optional<std::string> content;
        if (result == SQLITE_ROW)
        {
            if (const char* text = reinterpret_cast<const char*>(sqlite3_column_text(stmt_get_, 0));
                text != nullptr)
            {
                content = std::string{text};
            }
        }

        sqlite3_reset(stmt_get_);
        sqlite3_clear_bindings(stmt_get_);

        return content;
    }

    bool SqliteDb::put(const std::string_view key, const std::string_view value, const int64_t ttl_seconds) const
    {
        const int64_t expires_at = now_seconds() + ttl_seconds;

        sqlite3_bind_text(stmt_put_, 1, key.data(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt_put_, 2, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt_put_, 3, expires_at);

        const int result = sqlite3_step(stmt_put_);

        sqlite3_reset(stmt_put_);
        sqlite3_clear_bindings(stmt_put_);

        return (result == SQLITE_OK) || (result == SQLITE_DONE);
    }

    bool SqliteDb::remove(std::string_view key) const
    {
        sqlite3_bind_text(stmt_remove_, 1, key.data(), static_cast<int>(key.size()), SQLITE_TRANSIENT);

        const int result = sqlite3_step(stmt_remove_);

        sqlite3_reset(stmt_remove_);
        sqlite3_clear_bindings(stmt_remove_);

        return (result == SQLITE_OK) || (result == SQLITE_DONE);
    }

    bool SqliteDb::evict_expired() const
    {
        const int64_t now = now_seconds();

        sqlite3_bind_int64(stmt_evict_expired_, 1, now);

        const int result = sqlite3_step(stmt_evict_expired_);

        sqlite3_reset(stmt_evict_expired_);
        sqlite3_clear_bindings(stmt_evict_expired_);

        return (result == SQLITE_OK) || (result == SQLITE_DONE);
    }

    bool SqliteDb::evict_oldest(const size_t count) const
    {
        sqlite3_bind_int64(stmt_evict_oldest_, 1, static_cast<int64_t>(count));

        const int result = sqlite3_step(stmt_evict_oldest_);

        sqlite3_reset(stmt_evict_oldest_);
        sqlite3_clear_bindings(stmt_evict_oldest_);

        return (result == SQLITE_OK) || (result == SQLITE_DONE);
    }

    void SqliteDb::checkpoint() const
    {
        int pn_log = 0;
        int pn_ckpt = 0;
        sqlite3_wal_checkpoint_v2(db_, "main", SQLITE_CHECKPOINT_PASSIVE, &pn_log, &pn_ckpt);
    }

    std::size_t SqliteDb::size_bytes() const
    {
        const int result = sqlite3_step(stmt_size_);

        // Read before reset: sqlite3_reset invalidates column values.
        std::size_t bytes = 0;
        if (result == SQLITE_ROW)
        {
            bytes = static_cast<std::size_t>(sqlite3_column_int64(stmt_size_, 0));
        }

        sqlite3_reset(stmt_size_);

        return bytes;
    }

    std::size_t SqliteDb::row_count() const
    {
        const int result = sqlite3_step(stmt_row_count_);

        // Read before reset: sqlite3_reset invalidates column values.
        std::size_t rows = 0;
        if (result == SQLITE_ROW)
        {
            rows = static_cast<std::size_t>(sqlite3_column_int64(stmt_row_count_, 0));
        }

        sqlite3_reset(stmt_row_count_);

        return rows;
    }

    int64_t SqliteDb::now_seconds()
    {
        return current_timestamp();
    }
} // namespace cppreference::db
