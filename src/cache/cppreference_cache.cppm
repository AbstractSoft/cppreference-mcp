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

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

export module cppreference.cache;

import cppreference.db;

namespace cppreference::cache
{
    // Best-effort document cache over SQLite, safe to use from several threads.
    //
    // Command Query Separation, carried through from the layer below: get()
    // answers and put() acts, and neither hands back a bool that a caller can
    // drop. Storage failures arrive as db::SqliteError, which leaves the choice
    // of what to do about them to the caller -- a failed write does not have to
    // fail the request whose page is already in hand.
    //
    // This module is one type, so the primary interface unit holds it directly: a
    // partition that only forwards a single class to a primary that only re-exports
    // it would be two files where one says everything.
    //
    // The destructor is declared here and defined in the implementation unit, so
    // the pimpl is destroyed by one compiled sequence rather than by an inline one
    // instantiated in every importer. Unlike SqliteDb and Client, this is not a
    // completeness requirement: db::SqliteDb arrives complete through the public
    // dependency, and an inline defaulted destructor compiles at a consumer's
    // destruction site -- checked by flipping it in this file and building a
    // consumer that imports only cppreference.cache.
    export class Cache
    {
    public:
        Cache(std::string_view db_path, int64_t ttl_seconds, std::size_t max_size_mb,
              std::size_t evict_check_interval = 50);
        ~Cache();
        Cache(const Cache&) = delete;
        Cache& operator=(const Cache&) = delete;
        Cache(Cache&&) = delete;
        Cache& operator=(Cache&&) = delete;

        // Returns the stored value, or std::nullopt when nothing is stored under
        // key -- absent and expired are the same answer to a caller. Throws
        // db::SqliteError when the read itself could not run.
        std::optional<std::string> get(std::string_view key) const;

        // Stores value under key, replacing whatever was there, and trims the
        // store back inside max_size_mb first. Throws db::SqliteError when the row
        // could not be written.
        void put(std::string_view key, std::string_view value) const;

    private:
        // Brings the store back under max_size_mb_, evicting the oldest rows. The
        // count is computed once rather than deleted one row at a time, because the
        // size signal is the file, and DELETE does not shrink a file.
        void enforce_size_limit() const;

        int64_t ttl_seconds_;
        std::size_t max_size_mb_;
        std::size_t evict_check_interval_;
        std::unique_ptr<db::SqliteDb> db_;
        mutable std::mutex mutex_;
        // Mutable because it only samples how often to run a cleanup pass: which
        // call number this is says nothing about what the cache holds.
        mutable std::atomic<int64_t> get_call_count_{0};
    };
} // namespace cppreference::cache
