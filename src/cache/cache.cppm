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
    // Bumped whenever a parser pass changes the converted markdown. The store holds
    // conversion output, not pages, so a row written by an older converter is not
    // old data -- it is wrong output, served with the same confidence as a fresh
    // one. Cache compares this with what the store was written by and clears the
    // rows on a mismatch.
    inline constexpr std::string_view converter_format_version = "1";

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
              std::size_t evict_check_interval = 50,
              std::string_view format_version = converter_format_version);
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

        // True when opening this store cleared it, because the rows in it were
        // written by a different converter. A query about what the constructor did,
        // which is what lets the server log the event: a day of unexpected cache
        // misses is otherwise indistinguishable from a cold start.
        [[nodiscard]] bool cleared_on_open() const noexcept;

    private:
        // Brings the store back under max_size_mb_, evicting the oldest rows. The
        // count is computed once rather than deleted one row at a time, because the
        // size signal is size_bytes() -- page_count * page_size -- and a DELETE only
        // moves pages to the freelist, leaving that product where it was.
        void enforce_size_limit() const;

        // Clears the store when it was written by a different converter, then
        // records the version this build writes. Runs once, from the constructor,
        // before any other thread can hold the object.
        void ensure_format_version() const;

        int64_t ttl_seconds_;
        std::size_t max_size_mb_;
        std::size_t evict_check_interval_;
        std::string format_version_;
        std::unique_ptr<db::SqliteDb> db_;
        mutable std::mutex mutex_;
        // Mutable because it only samples how often to run a cleanup pass: which
        // call number this is says nothing about what the cache holds.
        mutable std::atomic<int64_t> get_call_count_{0};
        // Mutable for the same reason as the mutex: ensure_format_version() is a
        // const command -- it changes the store, not the object's observable state --
        // and it is the only writer. Set before the object can be shared, read after.
        mutable bool cleared_on_open_ = false;
    };
} // namespace cppreference::cache
