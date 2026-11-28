#ifndef CPPREFERENCE_DB_HPP
#define CPPREFERENCE_DB_HPP

#include <cstdint>
#include <optional>
#include <sqlite3.h>
#include <stdexcept>
#include <string>
#include <string_view>

namespace cppreference::db
{
    // The SQLite layer's error channel. A command that could not do its work
    // throws this; it names the operation, carries the sqlite3 result code, and
    // quotes sqlite3's own explanation. Absence is not an error: a lookup that
    // found no row answers with std::nullopt, because "nothing stored" is a
    // result rather than a failure.
    class SqliteError : public std::runtime_error
    {
    public:
        SqliteError(std::string_view operation, int code, std::string_view detail);

        // The operation that failed, e.g. "prepare get" or "put".
        [[nodiscard]] const std::string& operation() const noexcept { return operation_; }

        // sqlite3 result code, e.g. SQLITE_READONLY or SQLITE_TOOBIG.
        [[nodiscard]] int code() const noexcept { return code_; }

    private:
        std::string operation_;
        int code_;
    };

    // Command Query Separation, and it is the interface's whole shape: the three
    // queries return something and change nothing, the three commands change
    // something and return nothing. There is no bool anywhere to ignore, so a
    // failed write cannot pass for a successful one.
    //
    // Methods are const because this class is a handle over sqlite3* and
    // sqlite3_stmt*, which are pointer-to-implementation: the handle does not
    // change when a row is written. Non-const commands would be the stronger
    // statement, but Cache reaches the store through the handle either way.
    class SqliteDb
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
        [[nodiscard]] size_t size_bytes() const;
        [[nodiscard]] size_t row_count() const;

        // ── Commands ──────────────────────────────────────────────────────────
        void put(std::string_view key, std::string_view value, int64_t ttl_seconds) const;
        void evict_expired() const;
        void evict_oldest(size_t count) const;

    private:
        static int64_t now_seconds();
        void init();
        // Releases what was opened so far. Called from the destructor and from
        // init()'s error path, because a throw from a constructor never runs the
        // destructor.
        void release();

        std::string path_;
        sqlite3* db_ = nullptr;
        sqlite3_stmt* stmt_get_ = nullptr;
        sqlite3_stmt* stmt_put_ = nullptr;
        sqlite3_stmt* stmt_evict_expired_ = nullptr;
        sqlite3_stmt* stmt_evict_oldest_ = nullptr;
        sqlite3_stmt* stmt_size_ = nullptr;
        sqlite3_stmt* stmt_row_count_ = nullptr;
    };
} // namespace cppreference::db

#endif // CPPREFERENCE_DB_HPP
