#ifndef CPPREFERENCE_SQLITE_ERROR_HPP
#define CPPREFERENCE_SQLITE_ERROR_HPP

#include <stdexcept>
#include <string>
#include <string_view>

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
    class SqliteError : public std::runtime_error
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

#endif // CPPREFERENCE_SQLITE_ERROR_HPP
