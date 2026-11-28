#ifndef CPPREFERENCE_STATEMENT_GUARD_HPP
#define CPPREFERENCE_STATEMENT_GUARD_HPP

#include <sqlite3.h>

namespace cppreference::db::detail
{
    // Returns a prepared statement to its initial state on every exit path.
    //
    // A stepped-but-unreset statement keeps its transaction open and its bindings
    // in place, so the next call on it would read the wrong row -- and a function
    // that returns early on a failed bind exits through here rather than
    // remembering to reset on each path by hand.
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
} // namespace cppreference::db::detail

#endif // CPPREFERENCE_STATEMENT_GUARD_HPP
