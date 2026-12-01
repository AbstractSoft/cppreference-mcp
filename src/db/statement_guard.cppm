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

#include <sqlite3.h>

export module cppreference.db:statement_guard;

namespace cppreference::db::detail
{
    // Returns a prepared statement to its initial state on every exit path.
    //
    // A stepped-but-unreset statement keeps its transaction open and its bindings
    // in place, so the next call on it would read the wrong row -- and a function
    // that returns early on a failed bind exits through here rather than
    // remembering to reset on each path by hand.
    //
    // An interface partition that the primary interface imports without
    // re-exporting it, which is how a module keeps a type for itself: units of
    // cppreference.db import this partition and name the guard, while an importer
    // of the module can reach the class but not name it. (It has to be an interface
    // partition rather than an implementation one for a dull reason — only an
    // interface partition may carry export declarations at all.)
    //
    // That also settles why it may speak sqlite3_stmt*: a type the C library owns,
    // with no business in an interface, sits behind a boundary consumers cannot see
    // through.
    export class StatementGuard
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
